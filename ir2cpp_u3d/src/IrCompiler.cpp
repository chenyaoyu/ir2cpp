#include "ir2cpp/IrCompiler.h"
#include "ir2cpp/PeMetadataParser.h"
#include "ir2cpp/IlParser.h"
#include "ir2cpp/IlToIrConverter.h"
#include "ir2cpp/IrOptimizer.h"
#include "ir2cpp/DllPackager.h"
#include "ir2cpp/IrOpcodes.h"
#include "ir2cpp/IlOpcodes.h"
#include "ir2cpp/SignatureParser.h"
#include "ir2cpp/AssemblyResolver.h"

#include <chrono>
#include <cstring>

namespace ir2cpp
{

    /**
     * FNV-1a哈希计算辅助函数
     * 对字符串计算FNV-1a哈希值，替代平台相关的std::hash
     * @param Str 输入字符串
     * @return FNV-1a哈希值
     */
    static uint64_t Fnv1aHashString(const FString& Str)
    {
        uint64_t Hash = 14695981039346656037ULL; /* FNV偏移基数 */
        for (char Ch : Str)
        {
            Hash ^= static_cast<uint64_t>(static_cast<uint8_t>(Ch));
            Hash *= 1099511628211ULL; /* FNV素数 */
        }
        return Hash;
    }

    /**
     * 将签名类型解析为稳定的类型全名字符串
     * 用于构建跨DLL一致的方法签名键
     * 对VALUETYPE/CLASS类型，通过Parser解析为实际类型全名
     * @param Parser PE元数据解析器，用于解析类型引用
     * @param SigType 签名类型
     * @return 类型全名字符串
     */
    static FString ResolveSignatureTypeName(FPeMetadataParser& Parser, const FSignatureType& SigType)
    {
        switch (SigType.ElementType)
        {
        case ELEMENT_TYPE_VOID:
            return "System.Void";
        case ELEMENT_TYPE_BOOLEAN:
            return "System.Boolean";
        case ELEMENT_TYPE_CHAR:
            return "System.Char";
        case ELEMENT_TYPE_I1:
            return "System.SByte";
        case ELEMENT_TYPE_U1:
            return "System.Byte";
        case ELEMENT_TYPE_I2:
            return "System.Int16";
        case ELEMENT_TYPE_U2:
            return "System.UInt16";
        case ELEMENT_TYPE_I4:
            return "System.Int32";
        case ELEMENT_TYPE_U4:
            return "System.UInt32";
        case ELEMENT_TYPE_I8:
            return "System.Int64";
        case ELEMENT_TYPE_U8:
            return "System.UInt64";
        case ELEMENT_TYPE_R4:
            return "System.Single";
        case ELEMENT_TYPE_R8:
            return "System.Double";
        case ELEMENT_TYPE_STRING:
            return "System.String";
        case ELEMENT_TYPE_OBJECT:
            return "System.Object";
        case ELEMENT_TYPE_TYPEDBYREF:
            return "System.TypedReference";
        case ELEMENT_TYPE_I:
            return "System.IntPtr";
        case ELEMENT_TYPE_U:
            return "System.UIntPtr";

        case ELEMENT_TYPE_PTR:
        {
            /* 指针类型：元素类型 + "*" */
            FString Inner = SigType.ElementTypePtr ? ResolveSignatureTypeName(Parser, *SigType.ElementTypePtr) : "?";
            return Inner + "*";
        }

        case ELEMENT_TYPE_BYREF:
        {
            /* 引用传递类型：元素类型 + "&" */
            FString Inner = SigType.ElementTypePtr ? ResolveSignatureTypeName(Parser, *SigType.ElementTypePtr) : "?";
            return Inner + "&";
        }

        case ELEMENT_TYPE_VALUETYPE:
        case ELEMENT_TYPE_CLASS:
        {
            /* 值类型或类类型：通过Parser解析为实际类型全名 */
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;
            /* 转换为PeMetadataParser::ResolveTypeName期望的编码格式 */
            int32_t RawEncoded = (RowIndex << 2) | Tag;
            FString ResolvedName = Parser.ResolveTypeName(RawEncoded);
            if (ResolvedName.empty())
            {
                /* 回退：使用标签+索引格式 */
                return "T" + std::to_string(Tag) + "_" + std::to_string(RowIndex);
            }
            return ResolvedName;
        }

        case ELEMENT_TYPE_VAR:
            /* 类级别泛型类型参数 */
            return "T" + std::to_string(SigType.GenericParamNumber);

        case ELEMENT_TYPE_MVAR:
            /* 方法级别泛型类型参数 */
            return "!!" + std::to_string(SigType.GenericParamNumber);

        case ELEMENT_TYPE_ARRAY:
        {
            /* 多维数组类型：元素类型 + [rank] */
            FString Inner = SigType.ElementTypePtr ? ResolveSignatureTypeName(Parser, *SigType.ElementTypePtr) : "?";
            FString Result = Inner + "[";
            for (int32_t i = 1; i < SigType.ArrayRank; ++i)
            {
                Result += ",";
            }
            Result += "]";
            return Result;
        }

        case ELEMENT_TYPE_GENERICINST:
        {
            /* 泛型实例化类型：基础类型<泛型参数列表> */
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;
            int32_t RawEncoded = (RowIndex << 2) | Tag;
            FString BaseName = Parser.ResolveTypeName(RawEncoded);
            if (BaseName.empty())
            {
                BaseName = "T" + std::to_string(Tag) + "_" + std::to_string(RowIndex);
            }
            FString Result = BaseName + "<";
            for (int32_t i = 0; i < SigType.GenericArgCount; ++i)
            {
                if (i > 0)
                {
                    Result += ",";
                }
                if (i < static_cast<int32_t>(SigType.GenericArgs.size()))
                {
                    Result += ResolveSignatureTypeName(Parser, SigType.GenericArgs[i]);
                }
                else
                {
                    Result += "?";
                }
            }
            Result += ">";
            return Result;
        }

        case ELEMENT_TYPE_SZARRAY:
        {
            /* 一维零基数组类型：元素类型 + "[]" */
            FString Inner = SigType.ElementTypePtr ? ResolveSignatureTypeName(Parser, *SigType.ElementTypePtr) : "?";
            return Inner + "[]";
        }

        case ELEMENT_TYPE_FNPTR:
            return "fnptr";

        case ELEMENT_TYPE_PINNED:
        {
            /* 固定类型：解析内部类型 */
            return SigType.ElementTypePtr ? ResolveSignatureTypeName(Parser, *SigType.ElementTypePtr) : "?";
        }

        case ELEMENT_TYPE_CMOD_REQD:
        case ELEMENT_TYPE_CMOD_OPT:
        {
            /* 修饰符类型：解析被修饰的类型 */
            return SigType.ModifiedType ? ResolveSignatureTypeName(Parser, *SigType.ModifiedType) : "?";
        }

        case ELEMENT_TYPE_SENTINEL:
            return "sentinel";

        default:
            return "?";
        }
    }

    FIrCompiler::FIrCompiler()
        : bVerbose_(false)
    {
    }

    FIrCompiler::~FIrCompiler() = default;

    bool FIrCompiler::Compile(const FCompileOptions& Options, FCompileStats& OutStats)
    {
        bVerbose_ = Options.bVerbose;

        Log("[IrCompiler] 开始编译: " + Options.InputDllPath);

        /* 读取 DLL 文件 */
        std::ifstream DllFile(Options.InputDllPath, std::ios::binary | std::ios::ate);
        if (!DllFile.is_open())
        {
            Log("[IrCompiler] 错误：无法打开输入文件: " + Options.InputDllPath);
            return false;
        }

        auto FileSize = DllFile.tellg();
        DllFile.seekg(0, std::ios::beg);

        TArray<uint8_t> DllData(static_cast<size_t>(FileSize));
        if (!DllFile.read(reinterpret_cast<char*>(DllData.data()), FileSize))
        {
            Log("[IrCompiler] 错误：无法读取输入文件");
            return false;
        }
        DllFile.close();

        /* 编译核心逻辑 */
        TArray<uint8_t> OutIrDllData;
        if (!CompileCore(DllData, Options, OutIrDllData, OutStats))
        {
            return false;
        }

        /* 写入输出文件 */
        std::ofstream OutFile(Options.OutputIrDllPath, std::ios::binary);
        if (!OutFile.is_open())
        {
            Log("[IrCompiler] 错误：无法创建输出文件: " + Options.OutputIrDllPath);
            return false;
        }

        OutFile.write(reinterpret_cast<const char*>(OutIrDllData.data()),
            OutIrDllData.size());
        OutFile.close();

        OutStats.OutputFileSize = static_cast<uint32_t>(OutIrDllData.size());

        Log("[IrCompiler] 编译完成，输出: " + Options.OutputIrDllPath);
        return true;
    }

    bool FIrCompiler::CompileFromMemory(const TArray<uint8_t>& DllData, const FCompileOptions& Options,
        TArray<uint8_t>& OutIrDllData, FCompileStats& OutStats)
    {
        bVerbose_ = Options.bVerbose;

        Log("[IrCompiler] 开始从内存编译");

        if (!CompileCore(DllData, Options, OutIrDllData, OutStats))
        {
            return false;
        }

        OutStats.OutputFileSize = static_cast<uint32_t>(OutIrDllData.size());

        Log("[IrCompiler] 从内存编译完成");
        return true;
    }

    bool FIrCompiler::CompileCore(const TArray<uint8_t>& DllData, const FCompileOptions& Options,
        TArray<uint8_t>& OutIrDllData, FCompileStats& OutStats)
    {
        auto StartTime = std::chrono::high_resolution_clock::now();

        /* 重置统计 */
        OutStats = FCompileStats();

        /* 第一步：解析 PE/CLI 元数据 */
        Log("[IrCompiler] 步骤1：解析 PE/CLI 元数据");

        FPeMetadataParser Parser;
        if (!Parser.ParseFromMemory(DllData))
        {
            Log("[IrCompiler] 错误：PE/CLI 元数据解析失败");
            return false;
        }

        Log("[IrCompiler] PE 解析完成: " +
            std::to_string(Parser.GetTypeDefs().size()) + " 类型, " +
            std::to_string(Parser.GetMethodDefs().size()) + " 方法, " +
            std::to_string(Parser.GetFieldDefs().size()) + " 字段");

        /* 第一步半：初始化程序集解析器（用于跨程序集类型引用） */
        Log("[IrCompiler] 步骤1.5：初始化程序集解析器");

        FAssemblyResolver AssemblyResolver;
        AssemblyResolver.InitializeCoreTypes();
        AssemblyResolver.RegisterAssembly("self", &Parser);

        /* 添加搜索路径 */
        for (const auto& SearchPath : Options.SearchPaths)
        {
            AssemblyResolver.AddSearchPath(SearchPath);
        }

        /* 尝试自动推断搜索路径（输入DLL所在目录） */
        if (!Options.InputDllPath.empty())
        {
            auto LastSlash = Options.InputDllPath.find_last_of("/\\");
            if (LastSlash != FString::npos)
            {
                FString DllDir = Options.InputDllPath.substr(0, LastSlash);
                AssemblyResolver.AddSearchPath(DllDir);
            }
        }

        /* 第二步：构建编译上下文 */
        Log("[IrCompiler] 步骤2：构建编译上下文");

        FIrpCompileContext Context;
        Context.bDheMode = Options.bDheMode;
        Context.AotSignatureHash = Options.AotSignatureHash;
        Context.MetadataParser = &Parser;
        Context.AssemblyResolverPtr = &AssemblyResolver;

        /* 创建签名解析器并设置到上下文 */
        FSignatureParser SigParser;
        Context.SignatureParserPtr = &SigParser;

        if (!BuildCompileContext(Parser, Context, Options, AssemblyResolver))
        {
            Log("[IrCompiler] 错误：构建编译上下文失败");
            return false;
        }

        /* 第二步半：DHE差分分析（DHE模式下，对比AOT参考DLL） */
        if (Options.bDheMode && !Options.AotDllPath.empty())
        {
            Log("[IrCompiler] 步骤2.5：DHE差分分析");

            /* 读取AOT参考DLL */
            std::ifstream AotFile(Options.AotDllPath, std::ios::binary | std::ios::ate);
            if (!AotFile.is_open())
            {
                Log("[IrCompiler] 警告：无法打开AOT参考DLL: " + Options.AotDllPath + "，跳过差分分析");
            }
            else
            {
                auto AotFileSize = AotFile.tellg();
                AotFile.seekg(0, std::ios::beg);
                TArray<uint8_t> AotDllData(static_cast<size_t>(AotFileSize));
                if (!AotFile.read(reinterpret_cast<char*>(AotDllData.data()), AotFileSize))
                {
                    Log("[IrCompiler] 警告：无法读取AOT参考DLL，跳过差分分析");
                }
                else
                {
                    AotFile.close();

                    /* 解析AOT参考DLL的PE元数据 */
                    FPeMetadataParser AotParser;
                    if (!AotParser.ParseFromMemory(AotDllData))
                    {
                        Log("[IrCompiler] 警告：AOT参考DLL的PE元数据解析失败，跳过差分分析");
                    }
                    else
                    {
                        /* 执行差分分析 */
                        if (!PerformDheDiffAnalysis(Parser, AotParser, Context))
                        {
                            Log("[IrCompiler] 警告：DHE差分分析失败");
                        }
                    }
                }
            }
        }
        else if (Options.bDheMode && Options.AotDllPath.empty())
        {
            /* DHE模式但未提供AOT参考DLL，所有方法标记为新增 */
            Log("[IrCompiler] DHE模式但未提供AOT参考DLL，所有方法标记为DHE新增");
            for (auto& MethodDef : Context.MethodDefs)
            {
                if (!MethodDef.bIsAbstract)
                {
                    MethodDef.bIsDheAdded = true;
                }
            }
        }

        /* 第三步：编译每个方法（解析 IL → 转换 IR → 优化） */
        Log("[IrCompiler] 步骤3：编译方法（IL → IR）");

        FIlParser IlParser;
        FIlToIrConverter Converter;
        FIrOptimizer Optimizer;

        int32_t CompiledCount = 0;

        for (int32_t i = 0; i < static_cast<int32_t>(Context.MethodDefs.size()); ++i)
        {
            if (!CompileMethod(Parser, IlParser, Converter, Optimizer, i, Context, Options))
            {
                Log("[IrCompiler] 警告：方法编译失败，索引: " + std::to_string(i));
                continue;
            }
            ++CompiledCount;
        }

        /* 第四步：统计 IR 指令总数 */
        for (const auto& IrMethod : Context.IrMethods)
        {
            OutStats.IrInstructionCount += static_cast<int32_t>(IrMethod.Instructions.size());
        }

        /* 第五步：序列化并打包为 .ir.dll */
        Log("[IrCompiler] 步骤4：序列化并打包");

        FString TempOutputPath = Options.OutputIrDllPath;
        if (TempOutputPath.empty())
        {
            TempOutputPath = "temp_output.ir.dll";
        }

        if (!FDllPackager::Package(Context, TempOutputPath))
        {
            Log("[IrCompiler] 错误：打包失败");
            return false;
        }

        /* 读取打包后的文件到内存 */
        std::ifstream PackedFile(TempOutputPath, std::ios::binary | std::ios::ate);
        if (PackedFile.is_open())
        {
            auto PackedSize = PackedFile.tellg();
            PackedFile.seekg(0, std::ios::beg);
            OutIrDllData.resize(static_cast<size_t>(PackedSize));
            PackedFile.read(reinterpret_cast<char*>(OutIrDllData.data()), PackedSize);
            PackedFile.close();
        }

        /* 计算编译耗时 */
        auto EndTime = std::chrono::high_resolution_clock::now();
        std::chrono::duration<double, std::milli> Duration = EndTime - StartTime;
        OutStats.CompileTimeMs = Duration.count();

        /* 填充统计信息 */
        OutStats.TypeCount = static_cast<int32_t>(Context.TypeDefs.size());
        OutStats.MethodCount = static_cast<int32_t>(Context.MethodDefs.size());
        OutStats.FieldCount = static_cast<int32_t>(Context.FieldDefs.size());
        OutStats.AotMethodCount = static_cast<int32_t>(Context.AotMethodRefs.size());
        OutStats.StringCount = static_cast<int32_t>(Context.StringTable.size());

        /* 统计异常处理器数量 */
        for (const auto& MethodDef : Context.MethodDefs)
        {
            OutStats.ExHandlerCount += static_cast<int32_t>(MethodDef.ExHandlers.size());
        }

        Log("[IrCompiler] 编译统计: " +
            std::to_string(OutStats.TypeCount) + " 类型, " +
            std::to_string(OutStats.MethodCount) + " 方法, " +
            std::to_string(OutStats.FieldCount) + " 字段, " +
            std::to_string(OutStats.IrInstructionCount) + " IR指令, " +
            std::to_string(OutStats.AotMethodCount) + " AOT引用, " +
            std::to_string(OutStats.StringCount) + " 字符串, " +
            std::to_string(OutStats.ExHandlerCount) + " 异常处理器, " +
            std::to_string(static_cast<int32_t>(OutStats.CompileTimeMs)) + "ms");

        return true;
    }

    bool FIrCompiler::BuildCompileContext(FPeMetadataParser& Parser, FIrpCompileContext& Context,
        const FCompileOptions& Options, FAssemblyResolver& AssemblyResolver)
    {
        const TArray<FTypeDefRow>& PeTypeDefs = Parser.GetTypeDefs();
        const TArray<FMethodDefRow>& PeMethodDefs = Parser.GetMethodDefs();
        const TArray<FFieldDefRow>& PeFieldDefs = Parser.GetFieldDefs();

        int32_t TypeDefCount = static_cast<int32_t>(PeTypeDefs.size());
        int32_t MethodDefCount = static_cast<int32_t>(PeMethodDefs.size());
        int32_t FieldDefCount = static_cast<int32_t>(PeFieldDefs.size());

        /* 第一步：遍历 TypeDef，构建 FIrpTypeDefinition */
        for (int32_t i = 0; i < TypeDefCount; ++i)
        {
            const FTypeDefRow& PeTypeDef = PeTypeDefs[i];

            FIrpTypeDefinition IrpTypeDef;
            IrpTypeDef.TypeIndex = i;
            IrpTypeDef.NameStringRef = Context.FindOrAddString(Parser.GetString(PeTypeDef.TypeNameIndex));
            IrpTypeDef.NamespaceStringRef = Context.FindOrAddString(Parser.GetString(PeTypeDef.TypeNamespaceIndex));
            IrpTypeDef.ParentTypeIndex = -1;
            IrpTypeDef.OuterTypeIndex = -1;
            IrpTypeDef.DeclaringMethodIndex = -1;
            IrpTypeDef.Flags = PeTypeDef.Flags;
            IrpTypeDef.VirtualMethodCount = 0;
            IrpTypeDef.InstanceSize = 0;
            IrpTypeDef.Alignment = 0;
            IrpTypeDef.bIsValueType = (PeTypeDef.Flags & 0x00000100) != 0; /* tdSealed + tdValueType */
            IrpTypeDef.bIsAbstract = (PeTypeDef.Flags & 0x00000080) != 0;
            IrpTypeDef.bIsInterface = (PeTypeDef.Flags & 0x00000020) != 0;
            IrpTypeDef.bIsSealed = (PeTypeDef.Flags & 0x00000100) != 0;
            IrpTypeDef.bIsEnum = false;
            IrpTypeDef.bIsDelegate = false;
            IrpTypeDef.bIsDheHotUpdate = Options.bDheMode;
            /* 版本 3 新增：HFA 字段初始化（后续由 ClassifyHfa 填充） */
            IrpTypeDef.bIsHfa = false;
            IrpTypeDef.HfaElementType = EIrpHfaElementType::None;
            IrpTypeDef.HfaElementCount = 0;
            /* 版本 4 新增：StructLayout 布局信息初始化（后续由 ClassLayout 表解析填充） */
            IrpTypeDef.LayoutKind = EIrpLayoutKind::Sequential;
            IrpTypeDef.PackSize = 0;
            IrpTypeDef.ClassSize = 0;

            /* 解析 Extends（TypeDefOrRef 编码索引） */
            if (PeTypeDef.ExtendsIndex != 0)
            {
                int32_t Tag = PeTypeDef.ExtendsIndex & 0x03;
                int32_t RowIndex = PeTypeDef.ExtendsIndex >> 2;
                if (Tag == 0 && RowIndex > 0) /* TypeDef */
                {
                    IrpTypeDef.ParentTypeIndex = RowIndex - 1;
                }
                else if (Tag == 1 && RowIndex > 0) /* TypeRef - 使用 AssemblyResolver 解析 */
                {
                    FResolvedTypeInfo ResolvedInfo;
                    if (AssemblyResolver.ResolveTypeRef(RowIndex - 1, Parser, ResolvedInfo))
                    {
                        /* 在当前程序集中查找同名类型 */
                        for (int32_t t = 0; t < TypeDefCount; ++t)
                        {
                            if (Parser.GetString(PeTypeDefs[t].TypeNameIndex) == ResolvedInfo.TypeName
                                && Parser.GetString(PeTypeDefs[t].TypeNamespaceIndex) == ResolvedInfo.Namespace)
                            {
                                IrpTypeDef.ParentTypeIndex = t;
                                break;
                            }
                        }
                        /* 如果是核心类型，使用核心类型索引 */
                        if (IrpTypeDef.ParentTypeIndex < 0)
                        {
                            IrpTypeDef.ParentTypeIndex = AssemblyResolver.GetCoreTypeIndex(
                                ResolvedInfo.TypeName, ResolvedInfo.Namespace);
                        }
                    }
                    else
                    {
                        /* 回退：在当前程序集中按名称搜索 */
                        FString RefName = Parser.GetString(Parser.GetTypeRefs()[RowIndex - 1].TypeNameIndex);
                        for (int32_t t = 0; t < TypeDefCount; ++t)
                        {
                            if (Parser.GetString(PeTypeDefs[t].TypeNameIndex) == RefName)
                            {
                                IrpTypeDef.ParentTypeIndex = t;
                                break;
                            }
                        }
                    }
                }
                else if (Tag == 2 && RowIndex > 0) /* TypeSpec */
                {
                    /* TypeSpec 暂时标记为 -1，后续通过签名解析更新 */
                    IrpTypeDef.ParentTypeIndex = -1;
                }
            }

            /* 填充字段索引列表（通过 FieldList 连续范围） */
            int32_t FieldStart = PeTypeDef.FieldListIndex - 1; /* PE 元数据索引从1开始 */
            int32_t FieldEnd = (i + 1 < TypeDefCount) ? (PeTypeDefs[i + 1].FieldListIndex - 1) : FieldDefCount;
            for (int32_t f = FieldStart; f < FieldEnd; ++f)
            {
                IrpTypeDef.FieldIndices.push_back(f);
            }

            /* 填充方法索引列表（通过 MethodList 连续范围） */
            int32_t MethodStart = PeTypeDef.MethodListIndex - 1; /* PE 元数据索引从1开始 */
            int32_t MethodEnd = (i + 1 < TypeDefCount) ? (PeTypeDefs[i + 1].MethodListIndex - 1) : MethodDefCount;
            for (int32_t m = MethodStart; m < MethodEnd; ++m)
            {
                IrpTypeDef.MethodIndices.push_back(m);

                /* 统计虚方法数量 */
                if (PeMethodDefs[m].Flags & 0x0040) /* mdVirtual */
                {
                    ++IrpTypeDef.VirtualMethodCount;
                }
            }

            /* 检查是否为枚举类型（父类为 System.Enum） */
            if (IrpTypeDef.ParentTypeIndex >= 0 && IrpTypeDef.ParentTypeIndex < TypeDefCount)
            {
                FString ParentName = Parser.GetString(PeTypeDefs[IrpTypeDef.ParentTypeIndex].TypeNameIndex);
                if (ParentName == "Enum")
                {
                    IrpTypeDef.bIsEnum = true;
                }
                if (ParentName == "MulticastDelegate" || ParentName == "Delegate")
                {
                    IrpTypeDef.bIsDelegate = true;
                }
            }

            /* 版本 4 新增：解析 ClassLayout 表，获取 StructLayout 的 Pack 和 Size 属性 */
            /* ClassLayout 表的 ParentIndex 指向 TypeDef 表（1-based），需转换为 0-based */
            /* TypeAttributes 的 LayoutMask 位域（位3-4，掩码 0x18）决定布局种类 */
            /*   0x00=Auto, 0x08=Sequential, 0x10=Explicit（对应 System.Reflection.TypeAttributes） */
            {
                const TArray<FClassLayoutRow>& ClassLayouts = Parser.GetClassLayouts();
                for (const auto& Layout : ClassLayouts)
                {
                    /* ClassLayout.ParentIndex 为 1-based 的 TypeDef 行索引 */
                    if (Layout.ParentIndex - 1 == i)
                    {
                        IrpTypeDef.PackSize = Layout.PackingSize;
                        IrpTypeDef.ClassSize = Layout.ClassSize;
                        break;
                    }
                }

                /* 从 TypeAttributes 解析 LayoutKind（LayoutMask = 0x18，位3-4） */
                int32_t LayoutMask = PeTypeDef.Flags & 0x00000018;
                if (LayoutMask == 0x00000000)
                {
                    IrpTypeDef.LayoutKind = EIrpLayoutKind::Auto;
                }
                else if (LayoutMask == 0x00000008)
                {
                    IrpTypeDef.LayoutKind = EIrpLayoutKind::Sequential;
                }
                else if (LayoutMask == 0x00000010)
                {
                    IrpTypeDef.LayoutKind = EIrpLayoutKind::Explicit;
                }
            }

            Context.TypeDefs.push_back(IrpTypeDef);
        }

        /* 第二步：遍历 MethodDef，构建 FIrpMethodDefinition */
        for (int32_t i = 0; i < MethodDefCount; ++i)
        {
            const FMethodDefRow& PeMethodDef = PeMethodDefs[i];

            FIrpMethodDefinition IrpMethodDef;
            IrpMethodDef.MethodIndex = i;
            IrpMethodDef.NameStringRef = Context.FindOrAddString(Parser.GetString(PeMethodDef.NameIndex));
            IrpMethodDef.IrCodeOffset = -1; /* 初始为 -1，序列化时更新 */
            IrpMethodDef.IrCodeSize = 0;
            IrpMethodDef.LocalCount = 0;
            IrpMethodDef.ParamCount = 0;
            IrpMethodDef.RegCount = 0;
            IrpMethodDef.Slot = -1;
            IrpMethodDef.Flags = PeMethodDef.Flags;
            IrpMethodDef.bIsStatic = (PeMethodDef.Flags & 0x0010) != 0; /* mdStatic */
            IrpMethodDef.bIsVirtual = (PeMethodDef.Flags & 0x0040) != 0; /* mdVirtual */
            IrpMethodDef.bIsAbstract = (PeMethodDef.Flags & 0x0400) != 0; /* mdAbstract */
            IrpMethodDef.bIsCtor = (PeMethodDef.Flags & 0x1800) != 0; /* mdRTSpecialName | mdSpecialName */
            IrpMethodDef.bIsDheReplaced = false;
            IrpMethodDef.bIsDheAdded = false;
            /* 版本 3 新增：变参方法和返回类型大小初始化（后续通过签名解析填充） */
            IrpMethodDef.bIsVarArg = false;
            IrpMethodDef.ReturnTypeSize = 0;

            /* 确定声明类型（通过 TypeDef 的方法范围反查） */
            IrpMethodDef.DeclaringTypeIndex = -1;
            for (int32_t t = 0; t < TypeDefCount; ++t)
            {
                int32_t MethodStart = PeTypeDefs[t].MethodListIndex - 1;
                int32_t MethodEnd = (t + 1 < TypeDefCount) ? (PeTypeDefs[t + 1].MethodListIndex - 1) : MethodDefCount;
                if (i >= MethodStart && i < MethodEnd)
                {
                    IrpMethodDef.DeclaringTypeIndex = t;
                    break;
                }
            }

            /* 填充参数类型索引列表（通过 ParamList 连续范围） */
            int32_t ParamStart = PeMethodDef.ParamListIndex - 1; /* PE 元数据索引从1开始 */
            int32_t ParamEnd = (i + 1 < MethodDefCount) ? (PeMethodDefs[i + 1].ParamListIndex - 1) : Parser.GetTableRowCount(0x08);
            IrpMethodDef.ParamCount = ParamEnd - ParamStart;
            for (int32_t p = 0; p < IrpMethodDef.ParamCount; ++p)
            {
                /* 参数类型索引暂时使用 0（占位），后续通过签名解析更新 */
                IrpMethodDef.ParameterTypeIndices.push_back(0);
            }

            /* 计算虚表槽位 */
            if (IrpMethodDef.bIsVirtual && IrpMethodDef.DeclaringTypeIndex >= 0)
            {
                int32_t VirtualSlot = 0;
                int32_t MethodStart = PeTypeDefs[IrpMethodDef.DeclaringTypeIndex].MethodListIndex - 1;
                for (int32_t m = MethodStart; m < i; ++m)
                {
                    if (PeMethodDefs[m].Flags & 0x0040) /* mdVirtual */
                    {
                        ++VirtualSlot;
                    }
                }
                IrpMethodDef.Slot = static_cast<int16_t>(VirtualSlot);
            }

            Context.MethodDefs.push_back(IrpMethodDef);
        }

        /* 第三步：遍历 FieldDef，构建 FIrpFieldDefinition */
        for (int32_t i = 0; i < FieldDefCount; ++i)
        {
            const FFieldDefRow& PeFieldDef = PeFieldDefs[i];

            FIrpFieldDefinition IrpFieldDef;
            IrpFieldDef.FieldIndex = i;
            IrpFieldDef.NameStringRef = Context.FindOrAddString(Parser.GetString(PeFieldDef.NameIndex));
            IrpFieldDef.FieldTypeIndex = 0; /* 暂时占位，后续通过签名解析更新 */
            IrpFieldDef.Offset = 0; /* 暂时占位，后续通过类布局计算更新 */
            IrpFieldDef.Flags = PeFieldDef.Flags;
            IrpFieldDef.bIsStatic = (PeFieldDef.Flags & 0x0010) != 0; /* fdStatic */
            IrpFieldDef.bIsLiteral = (PeFieldDef.Flags & 0x0040) != 0; /* fdLiteral */

            /* 确定声明类型（通过 TypeDef 的字段范围反查） */
            IrpFieldDef.DeclaringTypeIndex = -1;
            for (int32_t t = 0; t < TypeDefCount; ++t)
            {
                int32_t FieldStart = PeTypeDefs[t].FieldListIndex - 1;
                int32_t FieldEnd = (t + 1 < TypeDefCount) ? (PeTypeDefs[t + 1].FieldListIndex - 1) : FieldDefCount;
                if (i >= FieldStart && i < FieldEnd)
                {
                    IrpFieldDef.DeclaringTypeIndex = t;
                    break;
                }
            }

            /* 字段偏移暂时占位为 0，后续由 ComputeAllTypeSizes 和字段布局计算步骤精确填充 */
            if (IrpFieldDef.DeclaringTypeIndex >= 0 && !IrpFieldDef.bIsStatic)
            {
                IrpFieldDef.Offset = 0;
            }

            Context.FieldDefs.push_back(IrpFieldDef);
        }

        /* 第四步：构建 AOT 方法引用（DHE 模式） */
        if (Options.bDheMode)
        {
            for (int32_t i = 0; i < MethodDefCount; ++i)
            {
                const FMethodDefRow& PeMethodDef = PeMethodDefs[i];

                /* 抽象方法或无 RVA 的方法为 AOT 方法 */
                if ((PeMethodDef.Flags & 0x0400) || PeMethodDef.Rva == 0)
                {
                    FIrpAotMethodRef AotRef;
                    AotRef.MethodNameStringRef = Context.FindOrAddString(Parser.GetString(PeMethodDef.NameIndex));

                    /* 获取声明类型信息 */
                    int32_t DeclTypeIndex = -1;
                    for (int32_t t = 0; t < TypeDefCount; ++t)
                    {
                        int32_t MethodStart = PeTypeDefs[t].MethodListIndex - 1;
                        int32_t MethodEnd = (t + 1 < TypeDefCount) ? (PeTypeDefs[t + 1].MethodListIndex - 1) : MethodDefCount;
                        if (i >= MethodStart && i < MethodEnd)
                        {
                            DeclTypeIndex = t;
                            break;
                        }
                    }

                    if (DeclTypeIndex >= 0)
                    {
                        AotRef.TypeNameStringRef = Context.FindOrAddString(Parser.GetString(PeTypeDefs[DeclTypeIndex].TypeNameIndex));
                        AotRef.TypeNamespaceStringRef = Context.FindOrAddString(Parser.GetString(PeTypeDefs[DeclTypeIndex].TypeNamespaceIndex));
                    }
                    else
                    {
                        AotRef.TypeNameStringRef = Context.FindOrAddString("");
                        AotRef.TypeNamespaceStringRef = Context.FindOrAddString("");
                    }

                    AotRef.MethodSignatureRef = Context.FindOrAddString("");
                    AotRef.MethodToken = 0x06000001 | static_cast<uint32_t>(i); /* MethodDef Token */
                    AotRef.bIsVirtual = (PeMethodDef.Flags & 0x0040) != 0;
                    AotRef.bIsStatic = (PeMethodDef.Flags & 0x0010) != 0;

                    Context.AotMethodRefs.push_back(AotRef);
                }
            }
        }

        /* 第五步：解析字段签名，填充 FieldTypeIndex 和 FieldTypeIndices（版本 3 新增） */
        /* 遍历所有 FieldDef，解析签名获取字段类型索引 */
        for (int32_t i = 0; i < FieldDefCount; ++i)
        {
            int32_t FieldTypeId = ResolveFieldTypeId(Parser, i, Context);
            if (FieldTypeId >= 0)
            {
                Context.FieldDefs[i].FieldTypeIndex = FieldTypeId;
            }
        }

        /* 遍历所有 TypeDef，填充 FieldTypeIndices（与 FieldIndices 一一对应） */
        for (int32_t i = 0; i < TypeDefCount; ++i)
        {
            FIrpTypeDefinition& TypeDef = Context.TypeDefs[i];
            TypeDef.FieldTypeIndices.clear();
            TypeDef.FieldTypeIndices.reserve(TypeDef.FieldIndices.size());
            for (int32_t FieldIdx : TypeDef.FieldIndices)
            {
                if (FieldIdx >= 0 && FieldIdx < static_cast<int32_t>(Context.FieldDefs.size()))
                {
                    TypeDef.FieldTypeIndices.push_back(Context.FieldDefs[FieldIdx].FieldTypeIndex);
                }
                else
                {
                    TypeDef.FieldTypeIndices.push_back(-1);
                }
            }
        }

        /* 第六步：执行 HFA 识别算法（版本 3 新增） */
        /* 遍历所有 ValueType，识别 HFA 类型并填充 HFA 信息 */
        for (int32_t i = 0; i < TypeDefCount; ++i)
        {
            FIrpTypeDefinition& TypeDef = Context.TypeDefs[i];
            TypeDef.bIsHfa = false;
            TypeDef.HfaElementType = EIrpHfaElementType::None;
            TypeDef.HfaElementCount = 0;

            EIrpHfaElementType HfaElementType = EIrpHfaElementType::None;
            uint8_t HfaElementCount = 0;
            if (ClassifyHfa(TypeDef, Context, HfaElementType, HfaElementCount))
            {
                TypeDef.bIsHfa = true;
                TypeDef.HfaElementType = HfaElementType;
                TypeDef.HfaElementCount = HfaElementCount;
            }
        }

        /* 第七步：精确计算字段大小、对齐和偏移（版本 3 新增） */
        /* 计算所有字段的大小和对齐，然后计算值类型和引用类型的实例大小 */
        /* 最后根据字段大小和对齐精确计算每个字段的偏移 */
        ComputeAllTypeSizes(Context);

        /* 第八步：根据精确的字段大小和对齐，计算每个字段的偏移 */
        /* 值类型字段偏移从 0 开始（无对象头），引用类型字段偏移从父类 InstanceSize 开始 */
        /* 引用类型子类字段必须从父类布局结束位置开始，确保与 AOT 侧布局一致 */
        /* 版本 4 新增：支持 LayoutKind.Explicit（使用 FieldLayout 表的显式偏移）和 Pack 属性 */
        {
            /* 获取 FieldLayout 表，用于 Explicit 布局的字段偏移 */
            const TArray<FFieldLayoutRow>& FieldLayouts = Parser.GetFieldLayouts();

            for (int32_t t = 0; t < TypeDefCount; ++t)
            {
                FIrpTypeDefinition& TypeDef = Context.TypeDefs[t];
                if (TypeDef.bIsInterface)
                {
                    continue;
                }

                /* 版本 4 新增：Explicit 布局使用 FieldLayout 表的显式偏移 */
                if (TypeDef.LayoutKind == EIrpLayoutKind::Explicit)
                {
                    /* 显式布局：每个字段的偏移由 FieldLayout 表指定 */
                    for (int32_t FieldIdx : TypeDef.FieldIndices)
                    {
                        if (FieldIdx < 0 || FieldIdx >= static_cast<int32_t>(Context.FieldDefs.size()))
                        {
                            continue;
                        }

                        FIrpFieldDefinition& FieldDef = Context.FieldDefs[FieldIdx];
                        if (FieldDef.bIsStatic || FieldDef.bIsLiteral)
                        {
                            continue;
                        }

                        /* 查找 FieldLayout 表中该字段的显式偏移 */
                        /* FieldLayout.FieldIndex 为 1-based 的 FieldDef 行索引 */
                        bool bFoundOffset = false;
                        for (const auto& FieldLayout : FieldLayouts)
                        {
                            if (FieldLayout.FieldIndex - 1 == FieldIdx)
                            {
                                FieldDef.Offset = FieldLayout.Offset;
                                bFoundOffset = true;
                                break;
                            }
                        }

                        /* 未找到显式偏移时保持偏移为 0（不应发生，Explicit 布局要求所有字段都有偏移） */
                        if (!bFoundOffset)
                        {
                            FieldDef.Offset = 0;
                        }
                    }

                    /* 显式布局下，实例大小取所有字段结束位置的最大值和 ClassSize 的较大值 */
                    if (TypeDef.ClassSize > 0)
                    {
                        TypeDef.InstanceSize = TypeDef.ClassSize;
                    }
                    continue;
                }

                /* Sequential 或 Auto 布局：按声明顺序计算偏移 */
                /* 值类型字段偏移从 0 开始，引用类型字段偏移从父类 InstanceSize 开始（跳过对象头和父类字段） */
                int32_t CurrentOffset = 0;
                if (TypeDef.bIsValueType)
                {
                    /* 值类型无对象头，字段从 0 开始 */
                    CurrentOffset = 0;
                }
                else
                {
                    /* 引用类型：跳过对象头（类型指针），并继承父类字段布局 */
                    CurrentOffset = static_cast<int32_t>(sizeof(void*));
                    if (TypeDef.ParentTypeIndex >= 0
                        && TypeDef.ParentTypeIndex < TypeDefCount)
                    {
                        const FIrpTypeDefinition& Parent = Context.TypeDefs[TypeDef.ParentTypeIndex];
                        /* 父类 InstanceSize 已包含对象头和父类字段，直接作为子类字段起始偏移 */
                        if (Parent.InstanceSize > CurrentOffset)
                        {
                            CurrentOffset = Parent.InstanceSize;
                        }
                    }
                }

                for (int32_t FieldIdx : TypeDef.FieldIndices)
                {
                    if (FieldIdx < 0 || FieldIdx >= static_cast<int32_t>(Context.FieldDefs.size()))
                    {
                        continue;
                    }

                    FIrpFieldDefinition& FieldDef = Context.FieldDefs[FieldIdx];

                    /* 静态字段和常量字段不参与实例布局 */
                    if (FieldDef.bIsStatic || FieldDef.bIsLiteral)
                    {
                        continue;
                    }

                    /* 按字段对齐要求对齐当前偏移 */
                    /* 版本 4 新增：Pack 属性限制字段最大对齐为 PackSize */
                    int32_t FieldAlignment = FieldDef.Alignment;
                    if (TypeDef.PackSize > 0 && FieldAlignment > TypeDef.PackSize)
                    {
                        FieldAlignment = TypeDef.PackSize;
                    }
                    if (FieldAlignment > 0)
                    {
                        CurrentOffset = (CurrentOffset + FieldAlignment - 1) & ~(FieldAlignment - 1);
                    }

                    FieldDef.Offset = CurrentOffset;
                    CurrentOffset += FieldDef.Size;
                }

                /* 版本 4 新增：ClassSize 属性确保实例大小不小于显式指定大小 */
                if (TypeDef.ClassSize > 0 && CurrentOffset < TypeDef.ClassSize)
                {
                    /* 仅值类型使用 ClassSize 作为实例大小下限，引用类型仍需考虑对象头 */
                    if (TypeDef.bIsValueType)
                    {
                        TypeDef.InstanceSize = TypeDef.ClassSize;
                    }
                }
            }
        }

        return true;
    }

    bool FIrCompiler::CompileMethod(FPeMetadataParser& Parser, FIlParser& IlParser,
        FIlToIrConverter& Converter, FIrOptimizer& Optimizer,
        int32_t MethodIndex, FIrpCompileContext& Context,
        const FCompileOptions& Options)
    {
        if (MethodIndex < 0 || MethodIndex >= static_cast<int32_t>(Context.MethodDefs.size()))
        {
            return false;
        }

        FIrpMethodDefinition& MethodDef = Context.MethodDefs[MethodIndex];

        /* 抽象方法或外部方法无方法体，跳过 */
        if (MethodDef.bIsAbstract)
        {
            MethodDef.IrCodeOffset = -1;
            return true;
        }

        /* DHE模式下，未变更的方法不需要编译为IR（运行时使用AOT版本） */
        if (Context.bDheMode && !MethodDef.bIsDheReplaced && !MethodDef.bIsDheAdded)
        {
            MethodDef.IrCodeOffset = -1;
            return true;
        }

        /* 获取方法体 IL 数据 */
        TArray<uint8_t> MethodBodyData;
        if (!Parser.GetMethodBody(MethodIndex, MethodBodyData))
        {
            /* 无方法体的方法（如 P/Invoke 或抽象方法），标记为 AOT */
            MethodDef.IrCodeOffset = -1;
            return true;
        }

        /* 解析 IL 字节码 */
        FIlMethodBody IlBody;
        if (!IlParser.ParseMethodBody(MethodBodyData, IlBody))
        {
            Log("[IrCompiler] 警告：IL 解析失败，方法索引: " + std::to_string(MethodIndex));
            MethodDef.IrCodeOffset = -1;
            return true;
        }

        /* IL → IR 转换 */
        FIrpMethod IrMethod;
        IrMethod.MethodDefIndex = MethodIndex;
        if (!Converter.Convert(IlBody, MethodDef, Context, IrMethod))
        {
            Log("[IrCompiler] 警告：IL→IR 转换失败，方法索引: " + std::to_string(MethodIndex));
            MethodDef.IrCodeOffset = -1;
            return true;
        }

        /* IR 优化（可选） */
        if (Options.bEnableOptimization)
        {
            Optimizer.Optimize(IrMethod);
        }

        /* 更新方法定义信息 */
        MethodDef.LocalCount = IrMethod.LocalCount;
        MethodDef.ParamCount = IrMethod.ParamCount;
        MethodDef.RegCount = IrMethod.RegCount;
        MethodDef.ExHandlers = IrMethod.ExHandlers;

        /* 添加 IR 方法到上下文 */
        Context.IrMethods.push_back(IrMethod);

        return true;
    }

    void FIrCompiler::Log(const FString& Message) const
    {
        if (bVerbose_)
        {
            std::cout << Message << std::endl;
        }
    }

    FString FIrCompiler::BuildMethodSignatureKey(FPeMetadataParser& Parser, int32_t MethodIndex)
    {
        const TArray<FMethodDefRow>& PeMethodDefs = Parser.GetMethodDefs();
        const TArray<FTypeDefRow>& PeTypeDefs = Parser.GetTypeDefs();

        if (MethodIndex < 0 || MethodIndex >= static_cast<int32_t>(PeMethodDefs.size()))
        {
            return "";
        }

        const FMethodDefRow& MethodDef = PeMethodDefs[MethodIndex];

        /* 获取方法名 */
        FString MethodName = Parser.GetString(MethodDef.NameIndex);

        /* 查找声明类型 */
        FString TypeName;
        FString TypeNamespace;
        int32_t MethodDefCount = static_cast<int32_t>(PeMethodDefs.size());
        int32_t TypeDefCount = static_cast<int32_t>(PeTypeDefs.size());
        for (int32_t t = 0; t < TypeDefCount; ++t)
        {
            int32_t MethodStart = PeTypeDefs[t].MethodListIndex - 1;
            int32_t MethodEnd = (t + 1 < TypeDefCount) ? (PeTypeDefs[t + 1].MethodListIndex - 1) : MethodDefCount;
            if (MethodIndex >= MethodStart && MethodIndex < MethodEnd)
            {
                TypeName = Parser.GetString(PeTypeDefs[t].TypeNameIndex);
                TypeNamespace = Parser.GetString(PeTypeDefs[t].TypeNamespaceIndex);
                break;
            }
        }

        /* 解析方法签名Blob获取参数类型名称 */
        FString ParamTypesStr;
        TArray<uint8_t> SigBlob = Parser.GetBlob(MethodDef.SignatureIndex);
        if (!SigBlob.empty())
        {
            FSignatureParser SigParser;
            FMethodSignature MethodSig;
            if (SigParser.ParseMethodSignature(SigBlob, MethodSig))
            {
                for (int32_t p = 0; p < static_cast<int32_t>(MethodSig.ParamTypes.size()); ++p)
                {
                    if (p > 0)
                    {
                        ParamTypesStr += ",";
                    }
                    ParamTypesStr += ResolveSignatureTypeName(Parser, MethodSig.ParamTypes[p]);
                }
            }
            else
            {
                /* 签名解析失败，回退到参数数量 */
                int32_t ParamStart = MethodDef.ParamListIndex - 1;
                int32_t ParamEnd = (MethodIndex + 1 < MethodDefCount) ? (PeMethodDefs[MethodIndex + 1].ParamListIndex - 1) : Parser.GetTableRowCount(0x08);
                int32_t ParamCount = ParamEnd - ParamStart;
                ParamTypesStr = std::to_string(ParamCount);
            }
        }
        else
        {
            /* 无签名Blob，回退到参数数量 */
            int32_t ParamStart = MethodDef.ParamListIndex - 1;
            int32_t ParamEnd = (MethodIndex + 1 < MethodDefCount) ? (PeMethodDefs[MethodIndex + 1].ParamListIndex - 1) : Parser.GetTableRowCount(0x08);
            int32_t ParamCount = ParamEnd - ParamStart;
            ParamTypesStr = std::to_string(ParamCount);
        }

        /* 构建签名键：Namespace.TypeName::MethodName(Type1,Type2,...)[flags=...] */
        FString SignatureKey = TypeNamespace + "." + TypeName + "::" + MethodName
            + "(" + ParamTypesStr + ")"
            + "[flags=" + std::to_string(MethodDef.Flags) + "]";

        return SignatureKey;
    }

    int32_t FIrCompiler::ResolveFieldTypeId(FPeMetadataParser& Parser, int32_t FieldDefIndex,
        FIrpCompileContext& Context)
    {
        const TArray<FFieldDefRow>& PeFieldDefs = Parser.GetFieldDefs();
        if (FieldDefIndex < 0 || FieldDefIndex >= static_cast<int32_t>(PeFieldDefs.size()))
        {
            return -1;
        }

        /* 获取字段签名 Blob */
        const FFieldDefRow& FieldDef = PeFieldDefs[FieldDefIndex];
        TArray<uint8_t> SigBlob = Parser.GetBlob(FieldDef.SignatureIndex);
        if (SigBlob.empty())
        {
            return -1;
        }

        /* 解析字段签名 */
        FFieldSignature FieldSig;
        if (!Context.SignatureParserPtr->ParseFieldSignature(SigBlob, FieldSig))
        {
            return -1;
        }

        const FSignatureType& SigType = FieldSig.FieldType;

        /* 基本类型：映射到核心类型索引 */
        switch (SigType.ElementType)
        {
        case ELEMENT_TYPE_VOID:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Void", "System");
        case ELEMENT_TYPE_BOOLEAN:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Boolean", "System");
        case ELEMENT_TYPE_CHAR:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Char", "System");
        case ELEMENT_TYPE_I1:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("SByte", "System");
        case ELEMENT_TYPE_U1:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Byte", "System");
        case ELEMENT_TYPE_I2:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Int16", "System");
        case ELEMENT_TYPE_U2:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("UInt16", "System");
        case ELEMENT_TYPE_I4:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Int32", "System");
        case ELEMENT_TYPE_U4:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("UInt32", "System");
        case ELEMENT_TYPE_I8:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Int64", "System");
        case ELEMENT_TYPE_U8:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("UInt64", "System");
        case ELEMENT_TYPE_R4:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Single", "System");
        case ELEMENT_TYPE_R8:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Double", "System");
        case ELEMENT_TYPE_STRING:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("String", "System");
        case ELEMENT_TYPE_OBJECT:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("Object", "System");
        case ELEMENT_TYPE_I:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("IntPtr", "System");
        case ELEMENT_TYPE_U:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("UIntPtr", "System");
        case ELEMENT_TYPE_TYPEDBYREF:
            return Context.AssemblyResolverPtr->GetCoreTypeIndex("TypedReference", "System");
        default:
            break;
        }

        /* VALUETYPE/CLASS：解析 TypeDefOrRef 编码 */
        if (SigType.ElementType == ELEMENT_TYPE_VALUETYPE || SigType.ElementType == ELEMENT_TYPE_CLASS)
        {
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;

            if (Tag == 0 && RowIndex > 0) /* TypeDef */
            {
                /* TypeDef 索引为 1-based，转换为 0-based */
                return RowIndex - 1;
            }
            else if (Tag == 1 && RowIndex > 0) /* TypeRef */
            {
                /* 通过 AssemblyResolver 解析 TypeRef */
                FResolvedTypeInfo ResolvedInfo;
                if (Context.AssemblyResolverPtr->ResolveTypeRef(RowIndex - 1, Parser, ResolvedInfo))
                {
                    /* 在当前程序集中查找同名类型 */
                    const TArray<FTypeDefRow>& PeTypeDefs = Parser.GetTypeDefs();
                    int32_t TypeDefCount = static_cast<int32_t>(PeTypeDefs.size());
                    for (int32_t t = 0; t < TypeDefCount; ++t)
                    {
                        if (Parser.GetString(PeTypeDefs[t].TypeNameIndex) == ResolvedInfo.TypeName
                            && Parser.GetString(PeTypeDefs[t].TypeNamespaceIndex) == ResolvedInfo.Namespace)
                        {
                            return t;
                        }
                    }
                    /* 如果是核心类型，使用核心类型索引 */
                    int32_t CoreIdx = Context.AssemblyResolverPtr->GetCoreTypeIndex(
                        ResolvedInfo.TypeName, ResolvedInfo.Namespace);
                    if (CoreIdx >= 0)
                    {
                        return CoreIdx;
                    }
                }
            }
            else if (Tag == 2 && RowIndex > 0) /* TypeSpec */
            {
                /* TypeSpec 暂时不支持，返回 -1 */
                return -1;
            }
        }

        /* SZARRAY/ARRAY/PTR/BYREF 等复杂类型暂时返回 -1 */
        return -1;
    }

    bool FIrCompiler::ClassifyHfa(const FIrpTypeDefinition& TypeDef,
        const FIrpCompileContext& Context,
        EIrpHfaElementType& OutElementType,
        uint8_t& OutElementCount)
    {
        OutElementType = EIrpHfaElementType::None;
        OutElementCount = 0;

        /* 规则 1：必须是值类型且非枚举 */
        if (!TypeDef.bIsValueType || TypeDef.bIsEnum)
        {
            return false;
        }

        /* 必须有字段 */
        if (TypeDef.FieldIndices.empty())
        {
            return false;
        }

        /* 遍历所有字段，检查是否为 HFA */
        EIrpHfaElementType ElementType = EIrpHfaElementType::None;
        uint8_t ElementCount = 0;

        for (int32_t FieldIdx : TypeDef.FieldIndices)
        {
            if (FieldIdx < 0 || FieldIdx >= static_cast<int32_t>(Context.FieldDefs.size()))
            {
                return false;
            }

            const FIrpFieldDefinition& FieldDef = Context.FieldDefs[FieldIdx];

            /* 静态字段和常量字段不计入 HFA */
            if (FieldDef.bIsStatic || FieldDef.bIsLiteral)
            {
                continue;
            }

            /* 获取字段类型索引 */
            int32_t FieldTypeIdx = FieldDef.FieldTypeIndex;

            /* 通过字段类型索引判断是否为 float 或 double */
            /* 核心类型索引：Single=10, Double=11 */
            if (FieldTypeIdx == 10) /* System.Single */
            {
                if (ElementType == EIrpHfaElementType::None)
                {
                    ElementType = EIrpHfaElementType::Float;
                }
                else if (ElementType != EIrpHfaElementType::Float)
                {
                    /* 字段类型不一致，不是 HFA */
                    return false;
                }
                ++ElementCount;
            }
            else if (FieldTypeIdx == 11) /* System.Double */
            {
                if (ElementType == EIrpHfaElementType::None)
                {
                    ElementType = EIrpHfaElementType::Double;
                }
                else if (ElementType != EIrpHfaElementType::Double)
                {
                    /* 字段类型不一致，不是 HFA */
                    return false;
                }
                ++ElementCount;
            }
            else
            {
                /* 非浮点类型字段，不是 HFA */
                return false;
            }
        }

        /* 规则 4：元素数量 1-4 */
        if (ElementCount < 1 || ElementCount > 4)
        {
            return false;
        }

        OutElementType = ElementType;
        OutElementCount = ElementCount;
        return true;
    }

    bool FIrCompiler::ComputeFieldSizeAndAlignment(FPeMetadataParser& Parser, int32_t FieldDefIndex,
        const FIrpCompileContext& Context, int32_t& OutSize, int32_t& OutAlignment)
    {
        OutSize = static_cast<int32_t>(sizeof(void*));
        OutAlignment = static_cast<int32_t>(sizeof(void*));

        const TArray<FFieldDefRow>& PeFieldDefs = Parser.GetFieldDefs();
        if (FieldDefIndex < 0 || FieldDefIndex >= static_cast<int32_t>(PeFieldDefs.size()))
        {
            return false;
        }

        /* 获取字段签名 Blob */
        const FFieldDefRow& FieldDef = PeFieldDefs[FieldDefIndex];
        TArray<uint8_t> SigBlob = Parser.GetBlob(FieldDef.SignatureIndex);
        if (SigBlob.empty())
        {
            return false;
        }

        /* 解析字段签名 */
        FFieldSignature FieldSig;
        if (!Context.SignatureParserPtr->ParseFieldSignature(SigBlob, FieldSig))
        {
            return false;
        }

        const FSignatureType& SigType = FieldSig.FieldType;
        const int32_t PtrSize = static_cast<int32_t>(sizeof(void*));

        /* 根据元素类型计算大小和对齐 */
        switch (SigType.ElementType)
        {
        case ELEMENT_TYPE_VOID:
            OutSize = 0;
            OutAlignment = 1;
            return true;
        case ELEMENT_TYPE_BOOLEAN:
        case ELEMENT_TYPE_I1:
        case ELEMENT_TYPE_U1:
            OutSize = 1;
            OutAlignment = 1;
            return true;
        case ELEMENT_TYPE_CHAR:
        case ELEMENT_TYPE_I2:
        case ELEMENT_TYPE_U2:
            OutSize = 2;
            OutAlignment = 2;
            return true;
        case ELEMENT_TYPE_I4:
        case ELEMENT_TYPE_U4:
        case ELEMENT_TYPE_R4:
            OutSize = 4;
            OutAlignment = 4;
            return true;
        case ELEMENT_TYPE_I8:
        case ELEMENT_TYPE_U8:
        case ELEMENT_TYPE_R8:
            OutSize = 8;
            OutAlignment = 8;
            return true;
        case ELEMENT_TYPE_I:
        case ELEMENT_TYPE_U:
            OutSize = PtrSize;
            OutAlignment = PtrSize;
            return true;
        case ELEMENT_TYPE_STRING:
        case ELEMENT_TYPE_OBJECT:
        case ELEMENT_TYPE_CLASS:
        case ELEMENT_TYPE_SZARRAY:
        case ELEMENT_TYPE_ARRAY:
        case ELEMENT_TYPE_FNPTR:
            OutSize = PtrSize;
            OutAlignment = PtrSize;
            return true;
        case ELEMENT_TYPE_PTR:
        case ELEMENT_TYPE_BYREF:
            OutSize = PtrSize;
            OutAlignment = PtrSize;
            return true;
        case ELEMENT_TYPE_TYPEDBYREF:
            /* TypedReference 为值类型，大小等于两个指针（类型+值），对齐为指针大小 */
            OutSize = PtrSize * 2;
            OutAlignment = PtrSize;
            return true;
        case ELEMENT_TYPE_VALUETYPE:
        {
            /* 值类型：解析 TypeDefOrRef 编码，递归计算大小 */
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;

            int32_t ValueTypeTypeDefIndex = -1;
            if (Tag == 0 && RowIndex > 0)
            {
                /* TypeDef 索引为 1-based，转换为 0-based */
                ValueTypeTypeDefIndex = RowIndex - 1;
            }
            else if (Tag == 1 && RowIndex > 0)
            {
                /* TypeRef：通过 AssemblyResolver 解析后在当前程序集查找 */
                FResolvedTypeInfo ResolvedInfo;
                if (Context.AssemblyResolverPtr->ResolveTypeRef(RowIndex - 1, const_cast<FPeMetadataParser&>(Parser), ResolvedInfo))
                {
                    const TArray<FTypeDefRow>& PeTypeDefs = Parser.GetTypeDefs();
                    int32_t TypeDefCount = static_cast<int32_t>(PeTypeDefs.size());
                    for (int32_t t = 0; t < TypeDefCount; ++t)
                    {
                        if (Parser.GetString(PeTypeDefs[t].TypeNameIndex) == ResolvedInfo.TypeName
                            && Parser.GetString(PeTypeDefs[t].TypeNamespaceIndex) == ResolvedInfo.Namespace)
                        {
                            ValueTypeTypeDefIndex = t;
                            break;
                        }
                    }
                }
            }

            if (ValueTypeTypeDefIndex < 0)
            {
                /* 无法解析的值类型，回退到指针大小（保守估计） */
                OutSize = PtrSize;
                OutAlignment = PtrSize;
                return false;
            }

            /* 递归计算值类型大小（防止循环引用） */
            TSet<int32_t> Visited;
            return ComputeValueTypeSizeAndAlignment(ValueTypeTypeDefIndex, Context, OutSize, OutAlignment, Visited);
        }
        case ELEMENT_TYPE_GENERICINST:
        {
            /* 泛型实例化：检查是值类型还是引用类型 */
            /* 对于泛型值类型实例化（如 List<int>.Enumerator），精确计算需要泛型实例化支持 */
            /* 当前阶段保守处理：泛型值类型返回 false 表示无法精确计算，调用方使用回退值 */
            /* 泛型引用类型实例化按指针大小处理 */
            if (!SigType.GenericArgs.empty() && SigType.GenericArgs[0].ElementType == ELEMENT_TYPE_VALUETYPE)
            {
                /* 泛型值类型实例化：无法精确计算，返回 false 让调用方使用回退值 */
                /* 精确计算需要泛型实例化支持，将在后续版本实现 */
                OutSize = PtrSize;
                OutAlignment = PtrSize;
                return false;
            }
            else
            {
                /* 泛型引用类型实例化 */
                OutSize = PtrSize;
                OutAlignment = PtrSize;
            }
            return true;
        }
        default:
            /* 未知类型，回退到指针大小 */
            OutSize = PtrSize;
            OutAlignment = PtrSize;
            return false;
        }
    }

    bool FIrCompiler::ComputeValueTypeSizeAndAlignment(int32_t TypeDefIndex,
        const FIrpCompileContext& Context, int32_t& OutSize, int32_t& OutAlignment,
        TSet<int32_t>& Visited)
    {
        OutSize = 0;
        OutAlignment = 1;

        /* 防止循环引用导致无限递归 */
        if (Visited.find(TypeDefIndex) != Visited.end())
        {
            return false;
        }
        Visited.insert(TypeDefIndex);

        if (TypeDefIndex < 0 || TypeDefIndex >= static_cast<int32_t>(Context.TypeDefs.size()))
        {
            return false;
        }

        const FIrpTypeDefinition& TypeDef = Context.TypeDefs[TypeDefIndex];

        /* 非值类型不适用此函数 */
        if (!TypeDef.bIsValueType)
        {
            OutSize = static_cast<int32_t>(sizeof(void*));
            OutAlignment = static_cast<int32_t>(sizeof(void*));
            return false;
        }

        /* 枚举类型底层为 int32 */
        if (TypeDef.bIsEnum)
        {
            OutSize = 4;
            OutAlignment = 4;
            return true;
        }

        /* 遍历所有字段，累加大小并取最大对齐 */
        int32_t CurrentOffset = 0;
        int32_t MaxAlignment = 1;

        for (int32_t FieldIdx : TypeDef.FieldIndices)
        {
            if (FieldIdx < 0 || FieldIdx >= static_cast<int32_t>(Context.FieldDefs.size()))
            {
                continue;
            }

            const FIrpFieldDefinition& FieldDef = Context.FieldDefs[FieldIdx];

            /* 静态字段和常量字段不计入实例大小 */
            if (FieldDef.bIsStatic || FieldDef.bIsLiteral)
            {
                continue;
            }

            /* 使用字段已计算的大小和对齐 */
            int32_t FieldSize = FieldDef.Size;
            int32_t FieldAlignment = FieldDef.Alignment;

            /* 版本 4 新增：Pack 属性限制字段最大对齐为 PackSize */
            if (TypeDef.PackSize > 0 && FieldAlignment > TypeDef.PackSize)
            {
                FieldAlignment = TypeDef.PackSize;
            }

            if (FieldAlignment > 0)
            {
                /* 对齐当前偏移 */
                CurrentOffset = (CurrentOffset + FieldAlignment - 1) & ~(FieldAlignment - 1);
                if (FieldAlignment > MaxAlignment)
                {
                    MaxAlignment = FieldAlignment;
                }
            }

            CurrentOffset += FieldSize;
        }

        /* 最终大小按最大对齐填充 */
        /* 版本 4 新增：Pack 属性限制整体对齐为 PackSize */
        if (TypeDef.PackSize > 0 && MaxAlignment > TypeDef.PackSize)
        {
            MaxAlignment = TypeDef.PackSize;
        }
        if (MaxAlignment > 0)
        {
            CurrentOffset = (CurrentOffset + MaxAlignment - 1) & ~(MaxAlignment - 1);
        }

        /* 版本 4 新增：ClassSize 属性确保实例大小不小于显式指定大小 */
        if (TypeDef.ClassSize > 0 && CurrentOffset < TypeDef.ClassSize)
        {
            CurrentOffset = TypeDef.ClassSize;
        }

        OutSize = CurrentOffset;
        OutAlignment = MaxAlignment;
        return true;
    }

    void FIrCompiler::ComputeAllTypeSizes(FIrpCompileContext& Context)
    {
        const int32_t PtrSize = static_cast<int32_t>(sizeof(void*));

        /* 第一遍：计算所有字段的大小和对齐（基于字段签名） */
        /* 注意：此时字段签名已解析，FieldTypeIndex 已填充 */
        /* 但字段大小和对齐还未计算，需要先计算字段大小 */
        /* 由于 ComputeFieldSizeAndAlignment 直接从签名解析，不依赖 FieldTypeIndex，可以独立调用 */

        /* 获取 PE 元数据解析器 */
        FPeMetadataParser* Parser = Context.MetadataParser;
        if (!Parser)
        {
            return;
        }

        /* 计算每个字段的大小和对齐 */
        for (size_t i = 0; i < Context.FieldDefs.size(); ++i)
        {
            int32_t FieldSize = PtrSize;
            int32_t FieldAlignment = PtrSize;
            ComputeFieldSizeAndAlignment(*Parser, static_cast<int32_t>(i), Context, FieldSize, FieldAlignment);
            Context.FieldDefs[i].Size = FieldSize;
            Context.FieldDefs[i].Alignment = FieldAlignment;
        }

        /* 第二遍：计算值类型的实例大小（递归，处理嵌套值类型） */
        /* 由于值类型可能嵌套，需要多次迭代直到所有值类型大小都稳定 */
        /* 迭代次数上限设为 32，覆盖深度嵌套场景（如多层嵌套的结构体） */
        const int32_t MaxIterations = 32;
        for (int32_t Iter = 0; Iter < MaxIterations; ++Iter)
        {
            bool bChanged = false;
            for (size_t i = 0; i < Context.TypeDefs.size(); ++i)
            {
                FIrpTypeDefinition& TypeDef = Context.TypeDefs[i];
                if (!TypeDef.bIsValueType || TypeDef.bIsEnum)
                {
                    continue;
                }

                int32_t InstanceSize = 0;
                int32_t Alignment = 1;
                TSet<int32_t> Visited;
                if (ComputeValueTypeSizeAndAlignment(static_cast<int32_t>(i), Context, InstanceSize, Alignment, Visited))
                {
                    if (InstanceSize != TypeDef.InstanceSize || Alignment != TypeDef.Alignment)
                    {
                        TypeDef.InstanceSize = InstanceSize;
                        TypeDef.Alignment = Alignment;
                        bChanged = true;
                    }
                }
            }

            /* 如果没有变化，提前退出 */
            if (!bChanged)
            {
                break;
            }
        }

        /* 第三遍：计算引用类型的实例大小（对象头 + 父类字段 + 子类字段布局） */
        /* 引用类型按继承层次从基类到派生类顺序计算，确保父类 InstanceSize 先稳定 */
        /* 由于 TypeDefs 的顺序可能不严格按继承层次，需要多次迭代直到稳定 */
        const int32_t RefMaxIterations = 8;
        for (int32_t Iter = 0; Iter < RefMaxIterations; ++Iter)
        {
            bool bChanged = false;
            for (size_t i = 0; i < Context.TypeDefs.size(); ++i)
            {
                FIrpTypeDefinition& TypeDef = Context.TypeDefs[i];
                if (TypeDef.bIsValueType || TypeDef.bIsInterface)
                {
                    continue;
                }

                /* 引用类型实例大小 = 对象头 + 父类实例字段 + 所有非静态字段大小（按对齐填充） */
                int32_t CurrentOffset = PtrSize; /* 跳过对象头（类型指针） */
                int32_t MaxAlignment = PtrSize;

                /* 累加父类实例大小（父类已包含对象头和父类字段） */
                if (TypeDef.ParentTypeIndex >= 0
                    && TypeDef.ParentTypeIndex < static_cast<int32_t>(Context.TypeDefs.size()))
                {
                    const FIrpTypeDefinition& Parent = Context.TypeDefs[TypeDef.ParentTypeIndex];
                    /* 父类的 InstanceSize 已包含对象头，直接作为起始偏移 */
                    if (Parent.InstanceSize > PtrSize)
                    {
                        CurrentOffset = Parent.InstanceSize;
                    }
                    if (Parent.Alignment > MaxAlignment)
                    {
                        MaxAlignment = Parent.Alignment;
                    }
                }

                /* 布局当前类型的非静态字段 */
                for (int32_t FieldIdx : TypeDef.FieldIndices)
                {
                    if (FieldIdx < 0 || FieldIdx >= static_cast<int32_t>(Context.FieldDefs.size()))
                    {
                        continue;
                    }

                    const FIrpFieldDefinition& FieldDef = Context.FieldDefs[FieldIdx];
                    if (FieldDef.bIsStatic || FieldDef.bIsLiteral)
                    {
                        continue;
                    }

                    int32_t FieldAlignment = FieldDef.Alignment;
                    /* 版本 4 新增：Pack 属性限制字段最大对齐为 PackSize */
                    if (TypeDef.PackSize > 0 && FieldAlignment > TypeDef.PackSize)
                    {
                        FieldAlignment = TypeDef.PackSize;
                    }
                    if (FieldAlignment > 0)
                    {
                        CurrentOffset = (CurrentOffset + FieldAlignment - 1) & ~(FieldAlignment - 1);
                        if (FieldAlignment > MaxAlignment)
                        {
                            MaxAlignment = FieldAlignment;
                        }
                    }

                    CurrentOffset += FieldDef.Size;
                }

                /* 最终大小按最大对齐填充 */
                /* 版本 4 新增：Pack 属性限制整体对齐为 PackSize */
                if (TypeDef.PackSize > 0 && MaxAlignment > TypeDef.PackSize)
                {
                    MaxAlignment = TypeDef.PackSize;
                }
                if (MaxAlignment > 0)
                {
                    CurrentOffset = (CurrentOffset + MaxAlignment - 1) & ~(MaxAlignment - 1);
                }

                /* 版本 4 新增：ClassSize 属性确保实例大小不小于显式指定大小 */
                if (TypeDef.ClassSize > 0 && CurrentOffset < TypeDef.ClassSize)
                {
                    CurrentOffset = TypeDef.ClassSize;
                }

                /* 检查是否发生变化（用于迭代终止判断） */
                if (CurrentOffset != TypeDef.InstanceSize || MaxAlignment != TypeDef.Alignment)
                {
                    TypeDef.InstanceSize = CurrentOffset;
                    TypeDef.Alignment = MaxAlignment;
                    bChanged = true;
                }
            }

            /* 如果没有变化，提前退出 */
            if (!bChanged)
            {
                break;
            }
        }
    }

    uint64_t FIrCompiler::ComputeMethodSignatureHash(FPeMetadataParser& Parser, int32_t MethodIndex)
    {
        const TArray<FMethodDefRow>& PeMethodDefs = Parser.GetMethodDefs();

        if (MethodIndex < 0 || MethodIndex >= static_cast<int32_t>(PeMethodDefs.size()))
        {
            return 0;
        }

        /* 使用BuildMethodSignatureKey构建包含参数类型的签名键 */
        FString SignatureKey = BuildMethodSignatureKey(Parser, MethodIndex);
        if (SignatureKey.empty())
        {
            return 0;
        }

        /* 使用FNV-1a计算名称哈希（替代平台相关的std::hash） */
        uint64_t NameHash = Fnv1aHashString(SignatureKey);

        /* 如果方法有IL体，将IL体字节也纳入哈希计算 */
        TArray<uint8_t> MethodBodyData;
        if (Parser.GetMethodBody(MethodIndex, MethodBodyData) && !MethodBodyData.empty())
        {
            /* 对IL方法体计算FNV-1a哈希 */
            uint64_t BodyHash = 14695981039346656037ULL; /* FNV偏移基数 */
            for (uint8_t Byte : MethodBodyData)
            {
                BodyHash ^= static_cast<uint64_t>(Byte);
                BodyHash *= 1099511628211ULL; /* FNV素数 */
            }
            /* 使用乘法组合名称哈希和IL体哈希（替代XOR，降低碰撞率） */
            return (NameHash * 1099511628211ULL) + BodyHash;
        }

        return NameHash;
    }

    bool FIrCompiler::PerformDheDiffAnalysis(FPeMetadataParser& HotUpdateParser,
        FPeMetadataParser& AotParser, FIrpCompileContext& Context)
    {
        const TArray<FMethodDefRow>& AotMethodDefs = AotParser.GetMethodDefs();
        int32_t AotMethodDefCount = static_cast<int32_t>(AotMethodDefs.size());

        /* 第一步：构建AOT方法签名映射（签名键 -> AOT方法索引） */
        TMap<FString, int32_t> AotMethodSignatureMap;
        for (int32_t i = 0; i < AotMethodDefCount; ++i)
        {
            /* 使用BuildMethodSignatureKey构建包含参数类型的签名键 */
            FString SignatureKey = BuildMethodSignatureKey(AotParser, i);
            if (!SignatureKey.empty())
            {
                AotMethodSignatureMap[SignatureKey] = i;
            }
        }

        Log("[IrCompiler] DHE差分分析：AOT方法签名映射构建完成，共 "
            + std::to_string(AotMethodSignatureMap.size()) + " 个AOT方法");

        /* 第二步：计算AOT方法的IL体哈希映射（签名键 -> IL体哈希） */
        TMap<FString, uint64_t> AotMethodBodyHashMap;
        for (const auto& Pair : AotMethodSignatureMap)
        {
            uint64_t Hash = ComputeMethodSignatureHash(AotParser, Pair.second);
            AotMethodBodyHashMap[Pair.first] = Hash;
        }

        /* 第三步：遍历热更新方法，与AOT进行差分比对 */
        int32_t ReplacedCount = 0;
        int32_t AddedCount = 0;
        int32_t UnchangedCount = 0;

        for (int32_t i = 0; i < static_cast<int32_t>(Context.MethodDefs.size()); ++i)
        {
            FIrpMethodDefinition& IrpMethodDef = Context.MethodDefs[i];

            /* 跳过抽象方法 */
            if (IrpMethodDef.bIsAbstract)
            {
                continue;
            }

            /* 使用BuildMethodSignatureKey构建包含参数类型的签名键 */
            FString SignatureKey = BuildMethodSignatureKey(HotUpdateParser, i);

            /* 在AOT方法签名映射中查找 */
            auto AotIt = AotMethodSignatureMap.find(SignatureKey);
            if (AotIt == AotMethodSignatureMap.end())
            {
                /* 方法在AOT中不存在，标记为新增 */
                IrpMethodDef.bIsDheAdded = true;
                ++AddedCount;
            }
            else
            {
                /* 方法在AOT中存在，比较IL体哈希 */
                uint64_t HotHash = ComputeMethodSignatureHash(HotUpdateParser, i);
                uint64_t AotHash = AotMethodBodyHashMap[SignatureKey];

                if (HotHash != AotHash)
                {
                    /* IL体不同，标记为替换 */
                    IrpMethodDef.bIsDheReplaced = true;
                    ++ReplacedCount;
                }
                else
                {
                    /* 方法未变更，不标记（运行时使用AOT版本） */
                    ++UnchangedCount;
                }
            }
        }

        Log("[IrCompiler] DHE差分分析完成: "
            + std::to_string(ReplacedCount) + " 替换, "
            + std::to_string(AddedCount) + " 新增, "
            + std::to_string(UnchangedCount) + " 未变更");

        return true;
    }

} // namespace ir2cpp

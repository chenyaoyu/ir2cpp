#include "ir2cpp/AssemblyResolver.h"

namespace ir2cpp
{

    /** TypeAttributes.Interface 标志位 */
    constexpr int32_t TYPE_ATTRIBUTE_INTERFACE = 0x20;

    /** TypeAttributes.Sealed 标志位 */
    constexpr int32_t TYPE_ATTRIBUTE_SEALED = 0x100;

    /** 构造函数 */
    FAssemblyResolver::FAssemblyResolver()
    {
    }

    /** 析构函数 */
    FAssemblyResolver::~FAssemblyResolver()
    {
    }

    /** 添加程序集搜索路径 */
    void FAssemblyResolver::AddSearchPath(const FString& SearchDir)
    {
        /* 避免重复添加 */
        for (const FString& ExistingPath : SearchPaths_)
        {
            if (ExistingPath == SearchDir)
            {
                return;
            }
        }
        SearchPaths_.push_back(SearchDir);
    }

    /** 注册一个已解析的程序集 */
    void FAssemblyResolver::RegisterAssembly(const FString& AssemblyName, FPeMetadataParser* Parser)
    {
        if (AssemblyName.empty())
        {
            return;
        }

        /* 查找或创建程序集信息 */
        auto It = Assemblies_.find(AssemblyName);
        if (It != Assemblies_.end())
        {
            /* 已存在，更新解析器 */
            if (Parser != nullptr)
            {
                It->second.Parser = TSharedPtr<FPeMetadataParser>(Parser);
            }
            return;
        }

        /* 创建新的程序集信息 */
        FAssemblyInfo Info;
        Info.Name = AssemblyName;
        Info.FullName = AssemblyName;
        if (Parser != nullptr)
        {
            Info.Parser = TSharedPtr<FPeMetadataParser>(Parser);

            /* AssemblyDef 表无公开访问接口，版本信息使用默认值 */
        }
        Assemblies_[AssemblyName] = Info;
    }

    /** 注册一个程序集文件路径 */
    bool FAssemblyResolver::RegisterAssemblyFile(const FString& AssemblyName, const FString& FilePath)
    {
        if (AssemblyName.empty() || FilePath.empty())
        {
            return false;
        }

        /* 检查文件是否存在 */
        if (!std::filesystem::exists(FilePath))
        {
            return false;
        }

        /* 创建解析器并解析文件 */
        TSharedPtr<FPeMetadataParser> Parser = std::make_shared<FPeMetadataParser>();
        if (!Parser->ParseFromFile(FilePath))
        {
            return false;
        }

        /* 创建程序集信息 */
        FAssemblyInfo Info;
        Info.Name = AssemblyName;
        Info.FullName = AssemblyName;
        Info.Parser = Parser;

        /* 尝试从 AssemblyRef 表获取版本信息（AssemblyDef 通常只有一行） */
        /* 通过 AssemblyDefs 获取版本号 - 使用 GetTableRowCount 判断是否存在 */
        if (Parser->GetTableRowCount(0x20) > 0)
        {
            /* AssemblyDef 表存在，但无法直接访问行数据 */
            /* 版本信息留空，后续按需获取 */
        }

        Assemblies_[AssemblyName] = Info;
        return true;
    }

    /** 解析 TypeRef 到具体的类型信息 */
    bool FAssemblyResolver::ResolveTypeRef(int32_t TypeRefIndex, FPeMetadataParser& SourceParser,
        FResolvedTypeInfo& OutTypeInfo)
    {
        /* 获取 TypeRef 行 */
        const TArray<FTypeRefRow>& TypeRefs = SourceParser.GetTypeRefs();
        if (TypeRefIndex < 0 || TypeRefIndex >= static_cast<int32_t>(TypeRefs.size()))
        {
            return false;
        }

        const FTypeRefRow& TypeRefRow = TypeRefs[TypeRefIndex];

        /* 读取类型名称和命名空间 */
        FString TypeName = SourceParser.GetString(TypeRefRow.TypeNameIndex);
        FString Namespace = SourceParser.GetString(TypeRefRow.TypeNamespaceIndex);

        if (TypeName.empty())
        {
            return false;
        }

        /* 解析 ResolutionScope 确定目标程序集 */
        FString TargetAssemblyName;
        ParseResolutionScope(TypeRefRow.ResolutionScopeIndex, SourceParser, TargetAssemblyName);

        /* 如果无法解析 ResolutionScope，尝试在所有已注册程序集中搜索 */
        if (TargetAssemblyName.empty())
        {
            /* 尝试通过核心类型映射推断程序集 */
            FString FullName = Namespace.empty() ? TypeName : (Namespace + "." + TypeName);
            if (IsCoreType(TypeName, Namespace))
            {
                /* 核心类型默认在 mscorlib 中 */
                TargetAssemblyName = "mscorlib";
            }
            else if (Namespace.find("UnityEngine") == 0)
            {
                /* UnityEngine 类型 */
                TargetAssemblyName = "UnityEngine";
            }
            else
            {
                /* 无法确定目标程序集 */
                return false;
            }
        }

        /* 尝试在目标程序集中查找类型 */
        FAssemblyInfo* TargetAssembly = nullptr;
        auto It = Assemblies_.find(TargetAssemblyName);
        if (It != Assemblies_.end())
        {
            TargetAssembly = &It->second;
        }
        else
        {
            /* 尝试懒加载程序集 */
            TargetAssembly = LoadAssembly(TargetAssemblyName);
        }

        if (TargetAssembly == nullptr || TargetAssembly->Parser == nullptr)
        {
            /* 程序集未注册且无法加载，但如果是核心类型，仍可返回基本信息 */
            OutTypeInfo.TypeName = TypeName;
            OutTypeInfo.Namespace = Namespace;
            OutTypeInfo.AssemblyName = TargetAssemblyName;
            OutTypeInfo.TypeDefIndex = -1;

            /* 根据核心类型映射设置类型属性 */
            FString FullName = Namespace.empty() ? TypeName : (Namespace + "." + TypeName);
            if (Namespace == "System")
            {
                if (TypeName == "ValueType" || TypeName == "Void" || TypeName == "Boolean"
                    || TypeName == "Byte" || TypeName == "SByte" || TypeName == "Int16"
                    || TypeName == "UInt16" || TypeName == "Int32" || TypeName == "UInt32"
                    || TypeName == "Int64" || TypeName == "UInt64" || TypeName == "Single"
                    || TypeName == "Double" || TypeName == "IntPtr" || TypeName == "UIntPtr")
                {
                    OutTypeInfo.bIsValueType = true;
                }
                else if (TypeName == "Enum")
                {
                    OutTypeInfo.bIsValueType = true;
                    OutTypeInfo.bIsEnum = true;
                }
                else if (TypeName == "Delegate" || TypeName == "MulticastDelegate")
                {
                    OutTypeInfo.bIsDelegate = true;
                }
            }

            return true;
        }

        /* 在目标程序集中搜索 TypeDef */
        int32_t TypeDefIndex = -1;
        if (FindTypeDefInAssembly(TypeName, Namespace, *TargetAssembly, TypeDefIndex))
        {
            BuildResolvedTypeInfo(TypeDefIndex, *TargetAssembly, OutTypeInfo);
            return true;
        }

        /* 未找到 TypeDef，返回基本信息 */
        OutTypeInfo.TypeName = TypeName;
        OutTypeInfo.Namespace = Namespace;
        OutTypeInfo.AssemblyName = TargetAssemblyName;
        OutTypeInfo.TypeDefIndex = -1;
        return true;
    }

    /** 通过名称解析类型 */
    bool FAssemblyResolver::ResolveTypeByName(const FString& TypeName, const FString& Namespace,
        const FString& AssemblyName, FResolvedTypeInfo& OutTypeInfo)
    {
        if (TypeName.empty())
        {
            return false;
        }

        FString FullName = Namespace.empty() ? TypeName : (Namespace + "." + TypeName);

        /* 如果指定了程序集名称，在该程序集中搜索 */
        if (!AssemblyName.empty())
        {
            FAssemblyInfo* Assembly = nullptr;
            auto It = Assemblies_.find(AssemblyName);
            if (It != Assemblies_.end())
            {
                Assembly = &It->second;
            }
            else
            {
                Assembly = LoadAssembly(AssemblyName);
            }

            if (Assembly != nullptr && Assembly->Parser != nullptr)
            {
                int32_t TypeDefIndex = -1;
                if (FindTypeDefInAssembly(TypeName, Namespace, *Assembly, TypeDefIndex))
                {
                    BuildResolvedTypeInfo(TypeDefIndex, *Assembly, OutTypeInfo);
                    return true;
                }
            }

            return false;
        }

        /* 未指定程序集，在所有已注册程序集中搜索 */
        for (auto& Pair : Assemblies_)
        {
            FAssemblyInfo& Assembly = Pair.second;
            if (Assembly.Parser == nullptr)
            {
                continue;
            }

            int32_t TypeDefIndex = -1;
            if (FindTypeDefInAssembly(TypeName, Namespace, Assembly, TypeDefIndex))
            {
                BuildResolvedTypeInfo(TypeDefIndex, Assembly, OutTypeInfo);
                return true;
            }
        }

        return false;
    }

    /** 检查类型是否为 mscorlib 核心类型 */
    bool FAssemblyResolver::IsCoreType(const FString& TypeName, const FString& Namespace) const
    {
        FString FullName = Namespace.empty() ? TypeName : (Namespace + "." + TypeName);
        return CoreTypeNames_.find(FullName) != CoreTypeNames_.end();
    }

    /** 获取核心类型的 IR 类型索引 */
    int32_t FAssemblyResolver::GetCoreTypeIndex(const FString& TypeName, const FString& Namespace) const
    {
        FString FullName = Namespace.empty() ? TypeName : (Namespace + "." + TypeName);
        auto It = CoreTypeMap_.find(FullName);
        if (It != CoreTypeMap_.end())
        {
            return It->second;
        }
        return -1;
    }

    /** 初始化核心类型映射表 */
    void FAssemblyResolver::InitializeCoreTypes()
    {
        CoreTypeMap_.clear();
        CoreTypeNames_.clear();

        /* mscorlib / System.Runtime 核心类型 */
        auto RegisterCoreType = [this](const FString& Namespace, const FString& TypeName, int32_t Index)
        {
            FString FullName = Namespace + "." + TypeName;
            CoreTypeMap_[FullName] = Index;
            CoreTypeNames_.insert(FullName);
        };

        /* System 命名空间核心类型 */
        RegisterCoreType("System", "Void", 0);
        RegisterCoreType("System", "Boolean", 1);
        RegisterCoreType("System", "Byte", 2);
        RegisterCoreType("System", "SByte", 3);
        RegisterCoreType("System", "Int16", 4);
        RegisterCoreType("System", "UInt16", 5);
        RegisterCoreType("System", "Int32", 6);
        RegisterCoreType("System", "UInt32", 7);
        RegisterCoreType("System", "Int64", 8);
        RegisterCoreType("System", "UInt64", 9);
        RegisterCoreType("System", "Single", 10);
        RegisterCoreType("System", "Double", 11);
        RegisterCoreType("System", "IntPtr", 12);
        RegisterCoreType("System", "UIntPtr", 13);
        RegisterCoreType("System", "String", 14);
        RegisterCoreType("System", "Object", 15);
        RegisterCoreType("System", "Type", 16);
        RegisterCoreType("System", "Array", 17);
        RegisterCoreType("System", "Exception", 18);
        RegisterCoreType("System", "Delegate", 19);
        RegisterCoreType("System", "MulticastDelegate", 20);
        RegisterCoreType("System", "Enum", 21);
        RegisterCoreType("System", "ValueType", 22);

        /* UnityEngine 核心类型 */
        RegisterCoreType("UnityEngine", "Object", 100);
        RegisterCoreType("UnityEngine", "GameObject", 101);
        RegisterCoreType("UnityEngine", "Component", 102);
        RegisterCoreType("UnityEngine", "MonoBehaviour", 103);
        RegisterCoreType("UnityEngine", "Transform", 104);
        RegisterCoreType("UnityEngine", "Vector2", 105);
        RegisterCoreType("UnityEngine", "Vector3", 106);
        RegisterCoreType("UnityEngine", "Vector4", 107);
        RegisterCoreType("UnityEngine", "Quaternion", 108);
        RegisterCoreType("UnityEngine", "Color", 109);
        RegisterCoreType("UnityEngine", "Matrix4x4", 110);
    }

    /** 获取已注册的程序集数量 */
    int32_t FAssemblyResolver::GetRegisteredAssemblyCount() const
    {
        return static_cast<int32_t>(Assemblies_.size());
    }

    /** 获取程序集信息 */
    const FAssemblyInfo* FAssemblyResolver::GetAssemblyInfo(const FString& AssemblyName) const
    {
        auto It = Assemblies_.find(AssemblyName);
        if (It != Assemblies_.end())
        {
            return &It->second;
        }
        return nullptr;
    }

    /** 在搜索路径中查找程序集文件 */
    bool FAssemblyResolver::FindAssemblyFile(const FString& AssemblyName, FString& OutFilePath)
    {
        OutFilePath.clear();

        for (const FString& SearchDir : SearchPaths_)
        {
            /* 尝试 AssemblyName.dll */
            FString Candidate = SearchDir + "\\" + AssemblyName + ".dll";
            if (std::filesystem::exists(Candidate))
            {
                OutFilePath = Candidate;
                return true;
            }

            /* 尝试使用正斜杠路径分隔符 */
            Candidate = SearchDir + "/" + AssemblyName + ".dll";
            if (std::filesystem::exists(Candidate))
            {
                OutFilePath = Candidate;
                return true;
            }

            /* 尝试在子目录中搜索 */
            try
            {
                for (const auto& Entry : std::filesystem::directory_iterator(SearchDir))
                {
                    if (Entry.is_directory())
                    {
                        FString SubPath = Entry.path().string() + "\\" + AssemblyName + ".dll";
                        if (std::filesystem::exists(SubPath))
                        {
                            OutFilePath = SubPath;
                            return true;
                        }
                    }
                }
            }
            catch (...)
            {
                /* 目录遍历失败，跳过 */
                continue;
            }
        }

        return false;
    }

    /** 加载程序集（懒加载） */
    FAssemblyInfo* FAssemblyResolver::LoadAssembly(const FString& AssemblyName)
    {
        if (AssemblyName.empty())
        {
            return nullptr;
        }

        /* 检查是否已加载 */
        auto It = Assemblies_.find(AssemblyName);
        if (It != Assemblies_.end())
        {
            return &It->second;
        }

        /* 在搜索路径中查找文件 */
        FString FilePath;
        if (!FindAssemblyFile(AssemblyName, FilePath))
        {
            return nullptr;
        }

        /* 解析文件 */
        TSharedPtr<FPeMetadataParser> Parser = std::make_shared<FPeMetadataParser>();
        if (!Parser->ParseFromFile(FilePath))
        {
            return nullptr;
        }

        /* 创建程序集信息并注册 */
        FAssemblyInfo Info;
        Info.Name = AssemblyName;
        Info.FullName = AssemblyName;
        Info.Parser = Parser;

        Assemblies_[AssemblyName] = Info;
        return &Assemblies_[AssemblyName];
    }

    /** 解析 ResolutionScope 编码索引 */
    void FAssemblyResolver::ParseResolutionScope(int32_t ResolutionScopeIndex, FPeMetadataParser& SourceParser,
        FString& OutAssemblyName)
    {
        OutAssemblyName.clear();

        if (ResolutionScopeIndex == 0)
        {
            return;
        }

        /* ResolutionScope 编码索引：2位标签
         * Tag 0: Module (0x00 表)
         * Tag 1: ModuleRef (0x1A 表)
         * Tag 2: AssemblyRef (0x23 表)
         * Tag 3: TypeRef (0x01 表) - 嵌套类型 */
        int32_t Tag = ResolutionScopeIndex & 0x03;
        int32_t Index = ResolutionScopeIndex >> 2;

        switch (Tag)
        {
        case 0:
        {
            /* Module - 当前模块，表示类型在当前程序集中 */
            OutAssemblyName = ""; /* 空表示当前程序集 */
            break;
        }
        case 1:
        {
            /* ModuleRef - 外部模块引用 */
            /* ModuleRef 表无公开访问接口，使用索引作为名称占位 */
            if (Index > 0 && SourceParser.GetTableRowCount(0x1A) > 0)
            {
                OutAssemblyName = FormatString("ModuleRef_%d", Index);
            }
            break;
        }
        case 2:
        {
            /* AssemblyRef - 外部程序集引用 */
            const TArray<FAssemblyRefRow>& AssemblyRefs = SourceParser.GetAssemblyRefs();
            int32_t RowIdx = Index - 1; /* 1-based 转 0-based */
            if (RowIdx >= 0 && RowIdx < static_cast<int32_t>(AssemblyRefs.size()))
            {
                OutAssemblyName = SourceParser.GetString(AssemblyRefs[RowIdx].NameIndex);
            }
            break;
        }
        case 3:
        {
            /* TypeRef - 嵌套类型，其 ResolutionScope 递归解析 */
            const TArray<FTypeRefRow>& TypeRefs = SourceParser.GetTypeRefs();
            int32_t RowIdx = Index - 1; /* 1-based 转 0-based */
            if (RowIdx >= 0 && RowIdx < static_cast<int32_t>(TypeRefs.size()))
            {
                /* 递归解析外层类型的 ResolutionScope */
                ParseResolutionScope(TypeRefs[RowIdx].ResolutionScopeIndex, SourceParser, OutAssemblyName);
            }
            break;
        }
        default:
            break;
        }
    }

    /** 在指定程序集中搜索类型定义 */
    bool FAssemblyResolver::FindTypeDefInAssembly(const FString& TypeName, const FString& Namespace,
        FAssemblyInfo& Assembly, int32_t& OutTypeDefIndex)
    {
        OutTypeDefIndex = -1;

        if (Assembly.Parser == nullptr)
        {
            return false;
        }

        const TArray<FTypeDefRow>& TypeDefs = Assembly.Parser->GetTypeDefs();

        for (int32_t i = 0; i < static_cast<int32_t>(TypeDefs.size()); ++i)
        {
            FString DefTypeName = Assembly.Parser->GetString(TypeDefs[i].TypeNameIndex);
            FString DefNamespace = Assembly.Parser->GetString(TypeDefs[i].TypeNamespaceIndex);

            if (DefTypeName == TypeName && DefNamespace == Namespace)
            {
                OutTypeDefIndex = i;
                return true;
            }
        }

        return false;
    }

    /** 从 TypeDef 构建 FResolvedTypeInfo */
    void FAssemblyResolver::BuildResolvedTypeInfo(int32_t TypeDefIndex, FAssemblyInfo& Assembly,
        FResolvedTypeInfo& OutTypeInfo)
    {
        if (Assembly.Parser == nullptr)
        {
            return;
        }

        const TArray<FTypeDefRow>& TypeDefs = Assembly.Parser->GetTypeDefs();
        if (TypeDefIndex < 0 || TypeDefIndex >= static_cast<int32_t>(TypeDefs.size()))
        {
            return;
        }

        const FTypeDefRow& TypeDef = TypeDefs[TypeDefIndex];

        /* 填充基本信息 */
        OutTypeInfo.TypeName = Assembly.Parser->GetString(TypeDef.TypeNameIndex);
        OutTypeInfo.Namespace = Assembly.Parser->GetString(TypeDef.TypeNamespaceIndex);
        OutTypeInfo.AssemblyName = Assembly.Name;
        OutTypeInfo.TypeDefIndex = TypeDefIndex;

        /* 检查是否接口 */
        OutTypeInfo.bIsInterface = (TypeDef.Flags & TYPE_ATTRIBUTE_INTERFACE) != 0;

        /* 解析基类信息（ExtendsIndex 是 TypeDefOrRef 编码索引） */
        OutTypeInfo.BaseTypeDefIndex = -1;
        if (TypeDef.ExtendsIndex != 0)
        {
            /* TypeDefOrRef 编码索引：2位标签
             * Tag 0: TypeDef, Tag 1: TypeRef, Tag 2: TypeSpec */
            int32_t Tag = TypeDef.ExtendsIndex & 0x03;
            int32_t Index = TypeDef.ExtendsIndex >> 2;

            switch (Tag)
            {
            case 0:
            {
                /* 基类是当前程序集中的 TypeDef */
                int32_t BaseRowIdx = Index - 1;
                if (BaseRowIdx >= 0 && BaseRowIdx < static_cast<int32_t>(TypeDefs.size()))
                {
                    OutTypeInfo.BaseTypeDefIndex = BaseRowIdx;
                    OutTypeInfo.BaseTypeName = Assembly.Parser->GetString(TypeDefs[BaseRowIdx].TypeNameIndex);
                    OutTypeInfo.BaseNamespace = Assembly.Parser->GetString(TypeDefs[BaseRowIdx].TypeNamespaceIndex);
                    OutTypeInfo.BaseAssemblyName = Assembly.Name;
                }
                break;
            }
            case 1:
            {
                /* 基类是 TypeRef（在其他程序集中） */
                const TArray<FTypeRefRow>& TypeRefs = Assembly.Parser->GetTypeRefs();
                int32_t BaseRowIdx = Index - 1;
                if (BaseRowIdx >= 0 && BaseRowIdx < static_cast<int32_t>(TypeRefs.size()))
                {
                    OutTypeInfo.BaseTypeName = Assembly.Parser->GetString(TypeRefs[BaseRowIdx].TypeNameIndex);
                    OutTypeInfo.BaseNamespace = Assembly.Parser->GetString(TypeRefs[BaseRowIdx].TypeNamespaceIndex);

                    /* 尝试获取基类所在程序集名称 */
                    FString BaseAssemblyName;
                    ParseResolutionScope(TypeRefs[BaseRowIdx].ResolutionScopeIndex,
                        *Assembly.Parser, BaseAssemblyName);
                    OutTypeInfo.BaseAssemblyName = BaseAssemblyName;
                }
                break;
            }
            case 2:
            {
                /* 基类是 TypeSpec，此处不深入解析 */
                break;
            }
            default:
                break;
            }
        }

        /* 判断是否值类型、枚举、委托 */
        /* 通过基类名称判断 */
        if (!OutTypeInfo.BaseTypeName.empty())
        {
            /* 检查是否继承自 System.ValueType */
            if (OutTypeInfo.BaseTypeName == "ValueType"
                && (OutTypeInfo.BaseNamespace == "System" || OutTypeInfo.BaseNamespace.empty()))
            {
                OutTypeInfo.bIsValueType = true;
            }

            /* 检查是否继承自 System.Enum */
            if (OutTypeInfo.BaseTypeName == "Enum"
                && (OutTypeInfo.BaseNamespace == "System" || OutTypeInfo.BaseNamespace.empty()))
            {
                OutTypeInfo.bIsValueType = true;
                OutTypeInfo.bIsEnum = true;
            }

            /* 检查是否继承自 System.Delegate 或 System.MulticastDelegate */
            if ((OutTypeInfo.BaseTypeName == "Delegate" || OutTypeInfo.BaseTypeName == "MulticastDelegate")
                && (OutTypeInfo.BaseNamespace == "System" || OutTypeInfo.BaseNamespace.empty()))
            {
                OutTypeInfo.bIsDelegate = true;
            }
        }

        /* 对于核心类型，直接通过名称判断（即使程序集未加载也能工作） */
        FString FullName = OutTypeInfo.Namespace.empty()
            ? OutTypeInfo.TypeName
            : (OutTypeInfo.Namespace + "." + OutTypeInfo.TypeName);

        if (OutTypeInfo.Namespace == "System")
        {
            if (OutTypeInfo.TypeName == "Void" || OutTypeInfo.TypeName == "Boolean"
                || OutTypeInfo.TypeName == "Byte" || OutTypeInfo.TypeName == "SByte"
                || OutTypeInfo.TypeName == "Int16" || OutTypeInfo.TypeName == "UInt16"
                || OutTypeInfo.TypeName == "Int32" || OutTypeInfo.TypeName == "UInt32"
                || OutTypeInfo.TypeName == "Int64" || OutTypeInfo.TypeName == "UInt64"
                || OutTypeInfo.TypeName == "Single" || OutTypeInfo.TypeName == "Double"
                || OutTypeInfo.TypeName == "IntPtr" || OutTypeInfo.TypeName == "UIntPtr"
                || OutTypeInfo.TypeName == "ValueType")
            {
                OutTypeInfo.bIsValueType = true;
            }
            else if (OutTypeInfo.TypeName == "Enum")
            {
                OutTypeInfo.bIsValueType = true;
                OutTypeInfo.bIsEnum = true;
            }
            else if (OutTypeInfo.TypeName == "Delegate" || OutTypeInfo.TypeName == "MulticastDelegate")
            {
                OutTypeInfo.bIsDelegate = true;
            }
        }
        else if (OutTypeInfo.Namespace == "UnityEngine")
        {
            /* UnityEngine 值类型 */
            if (OutTypeInfo.TypeName == "Vector2" || OutTypeInfo.TypeName == "Vector3"
                || OutTypeInfo.TypeName == "Vector4" || OutTypeInfo.TypeName == "Quaternion"
                || OutTypeInfo.TypeName == "Color" || OutTypeInfo.TypeName == "Matrix4x4")
            {
                OutTypeInfo.bIsValueType = true;
            }
        }
    }

} // namespace ir2cpp

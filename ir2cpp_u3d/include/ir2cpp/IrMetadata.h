#pragma once

#include "IrPlatform.h"
#include "IrMethod.h"

namespace ir2cpp
{

    /** PE元数据解析器前向声明 */
    class FPeMetadataParser;

    /** 程序集解析器前向声明 */
    class FAssemblyResolver;

    /** 签名解析器前向声明 */
    class FSignatureParser;

    /**
     * Token解析结果类别
     * 区分ResolveToken返回的索引指向的元数据类型
     */
    enum class ETokenResolveKind : uint8_t
    {
        TypeDef      = 0,  // 类型定义索引（指向Context.TypeDefs）
        MethodDef    = 1,  // 方法定义索引（指向Context.MethodDefs）
        FieldDef     = 2,  // 字段定义索引（指向Context.FieldDefs）
        MemberRef    = 3,  // 成员引用索引（指向MemberRef表，需运行时进一步解析）
        TypeSpec     = 4,  // 类型规范索引（指向TypeSpec表，泛型实例化等）
        MethodSpec   = 5,  // 方法规范索引（指向MethodSpec表，泛型方法实例化）
        UserString   = 6,  // 用户字符串索引（指向#US堆）
        CoreType     = 7,  // 核心类型索引（AssemblyResolver的核心类型映射）
        Invalid      = 0xFF,  // 无效解析结果
    };

    /**
     * Token解析结果结构
     * 替代原先的int32_t返回值，避免使用负索引或高位标记的脆弱方案
     * 携带解析结果的类别和索引，以及附加的元数据
     */
    struct FTokenResolveResult
    {
        /** 解析结果类别 */
        ETokenResolveKind Kind = ETokenResolveKind::Invalid;

        /** 解析后的索引（含义取决于Kind） */
        int32_t Index = -1;

        /** MemberRef专用：是否为字段引用（true=字段，false=方法） */
        bool bIsFieldRef = false;

        /** MemberRef专用：解析后的方法签名（仅方法引用有效） */
        bool bHasMethodSig = false;

        /** MemberRef专用：方法参数数量（仅方法引用有效） */
        int32_t MethodParamCount = 0;

        /** MemberRef专用：方法是否有返回值（仅方法引用有效） */
        bool bMethodHasReturn = false;

        /** MemberRef专用：方法是否为实例方法（仅方法引用有效） */
        bool bMethodIsInstance = false;

        /** MethodSpec专用：原始方法定义索引（MethodDef场景，-1表示未解析） */
        int32_t OriginalMethodIndex = -1;

        /** MethodSpec专用：泛型实例化参数数量 */
        int32_t GenericArgCount = 0;

        /** MethodSpec专用：泛型类型实参的类型索引列表（与GenericArgCount对应，-1表示未解析） */
        TArray<int32_t> GenericArgTypeIndices;

        /** MethodSpec专用：原始方法是否为MemberRef（true=MemberRef，false=MethodDef） */
        bool bOriginalIsMemberRef = false;

        /**
         * 判断解析结果是否有效
         * @return true 表示有效
         */
        bool IsValid() const
        {
            return Kind != ETokenResolveKind::Invalid && Index >= 0;
        }

        /**
         * 获取类型索引（仅TypeDef/CoreType类别有效）
         * @return 类型索引，无效返回-1
         */
        int32_t GetTypeIndex() const
        {
            return (Kind == ETokenResolveKind::TypeDef || Kind == ETokenResolveKind::CoreType)
                ? Index : -1;
        }

        /**
         * 获取方法索引（仅MethodDef类别有效）
         * @return 方法索引，无效返回-1
         */
        int32_t GetMethodIndex() const
        {
            return (Kind == ETokenResolveKind::MethodDef) ? Index : -1;
        }

        /**
         * 获取字段索引（仅FieldDef类别有效）
         * @return 字段索引，无效返回-1
         */
        int32_t GetFieldIndex() const
        {
            return (Kind == ETokenResolveKind::FieldDef) ? Index : -1;
        }

        /**
         * 获取字符串索引（仅UserString类别有效）
         * @return 字符串索引，无效返回-1
         */
        int32_t GetStringIndex() const
        {
            return (Kind == ETokenResolveKind::UserString) ? Index : -1;
        }

        /**
         * 获取MemberRef表索引（仅MemberRef类别有效）
         * @return MemberRef表索引，无效返回-1
         */
        int32_t GetMemberRefIndex() const
        {
            return (Kind == ETokenResolveKind::MemberRef) ? Index : -1;
        }

        /**
         * 获取TypeSpec表索引（仅TypeSpec类别有效）
         * @return TypeSpec表索引，无效返回-1
         */
        int32_t GetTypeSpecIndex() const
        {
            return (Kind == ETokenResolveKind::TypeSpec) ? Index : -1;
        }

        /**
         * 获取MethodSpec表索引（仅MethodSpec类别有效）
         * @return MethodSpec表索引，无效返回-1
         */
        int32_t GetMethodSpecIndex() const
        {
            return (Kind == ETokenResolveKind::MethodSpec) ? Index : -1;
        }
    };

    /**
     * HFA 元素类型枚举
     * 用于 ARM64 同构浮点聚合（HFA）分类
     * 0=None 表示非 HFA，1=Float 表示单精度浮点 HFA，2=Double 表示双精度浮点 HFA
     */
    enum class EIrpHfaElementType : uint8_t
    {
        None   = 0,  // 非 HFA
        Float  = 1,  // 单精度浮点 HFA（float）
        Double = 2,  // 双精度浮点 HFA（double）
    };

    /**
     * 类型布局种类枚举
     * 对应 System.Runtime.InteropServices.LayoutKind
     * 用于 StructLayout 属性解析，决定字段布局策略
     */
    enum class EIrpLayoutKind : uint8_t
    {
        Sequential = 0,  // 顺序布局（默认），字段按声明顺序排列
        Explicit   = 1,  // 显式布局，字段偏移由 FieldLayout 表指定
        Auto       = 2,  // 自动布局，运行时自由排列（当前按 Sequential 处理）
    };

    /**
     * IR 类型定义，编译期类型元数据
     * 对应C#的TypeDefinition和IL2CPP的Il2CppClass
     * 版本 3 新增：
     *   - FieldTypeIndices 字段类型索引列表（与 FieldIndices 一一对应），用于 HFA 识别和 ABI 分类
     *   - HFA 信息（bIsHfa/HfaElementType/HfaElementCount）用于 ARM64 struct 参数传递
     * 版本 4 新增：
     *   - LayoutKind/PackSize/ClassSize 布局信息，支持 StructLayout 属性解析
     */
    struct FIrpTypeDefinition
    {
        int32_t TypeIndex;                    // 类型索引
        int32_t NameStringRef;                // 类型名字符串引用（索引到字符串表）
        int32_t NamespaceStringRef;           // 命名空间字符串引用
        int32_t ParentTypeIndex;              // 父类型索引（-1 表示无父类，如System.Object）
        int32_t OuterTypeIndex;               // 外层类型索引（-1 表示无外层类型，用于嵌套类）
        int32_t DeclaringMethodIndex;         // 声明方法索引（-1 表示非泛型参数）
        TArray<int32_t> FieldIndices;         // 字段索引列表
        TArray<int32_t> FieldOffsets;         // 字段偏移量数组（与 FieldIndices 一一对应）
        // 版本 3 新增：字段类型索引列表（与 FieldIndices 一一对应），用于 HFA 识别和 struct 参数 ABI 分类
        TArray<int32_t> FieldTypeIndices;     // 字段类型索引列表
        TArray<int32_t> MethodIndices;        // 方法索引列表
        TArray<int32_t> InterfaceIndices;     // 接口索引列表
        TArray<int32_t> GenericArgIndices;    // 泛型参数索引列表
        int32_t InstanceSize;                 // 实例大小（字节）
        int32_t Alignment;                    // 对齐要求
        uint32_t Flags;                       // 类型标志（对应System.Reflection.TypeAttributes）
        int32_t VirtualMethodCount;           // 虚方法数量
        bool bIsValueType;                    // 是否值类型（struct）
        bool bIsAbstract;                     // 是否抽象类
        bool bIsInterface;                    // 是否接口
        bool bIsSealed;                       // 是否密封类
        bool bIsEnum;                         // 是否枚举
        bool bIsDelegate;                     // 是否委托
        bool bIsDheHotUpdate;                 // 是否DHE热更新类型
        // 版本 3 新增：HFA 信息（仅对 ValueType 有效），由编译器端 HFA 识别算法填充
        bool bIsHfa;                          // 是否 HFA（同构浮点聚合）
        EIrpHfaElementType HfaElementType;    // HFA 元素类型
        uint8_t HfaElementCount;              // HFA 元素数量（1-4，0 表示无 HFA）
        // 版本 4 新增：StructLayout 布局信息，由 ClassLayout 表解析填充
        EIrpLayoutKind LayoutKind;            // 布局种类（Sequential/Explicit/Auto）
        int32_t PackSize;                     // 打包大小（0 表示使用默认对齐，>0 表示最大对齐限制）
        int32_t ClassSize;                    // 类/结构体显式指定大小（0 表示不指定，>0 表示最小实例大小）
    };

    /**
     * IR 方法定义，编译期方法元数据
     * 对应C#的MethodDefinition和IL2CPP的MethodInfo
     * 版本 3 新增：
     *   - bIsVarArg 标记变参方法（如 Console.WriteLine(string, object[])）
     *   - ReturnTypeSize 返回类型大小，用于 struct 返回值缓冲区分配
     */
    struct FIrpMethodDefinition
    {
        int32_t MethodIndex;                  // 方法索引
        int32_t NameStringRef;                // 方法名字符串引用
        int32_t DeclaringTypeIndex;           // 声明类型索引
        int32_t ReturnTypeIndex;              // 返回类型索引
        TArray<int32_t> ParameterTypeIndices; // 参数类型索引列表
        int32_t IrCodeOffset;                 // IR 代码偏移（-1 表示 AOT 方法，无 IR）
        int32_t IrCodeSize;                   // IR 代码大小
        int32_t LocalCount;                   // 局部变量数
        int32_t ParamCount;                   // 参数数量
        int32_t RegCount;                     // 虚拟寄存器数
        int16_t Slot;                         // 虚表槽位（-1 表示非虚方法）
        uint16_t Flags;                       // 方法标志（对应System.Reflection.MethodAttributes）
        bool bIsStatic;                       // 是否静态方法
        bool bIsVirtual;                      // 是否虚方法
        bool bIsAbstract;                     // 是否抽象方法
        bool bIsCtor;                         // 是否构造函数
        bool bIsDheReplaced;                  // 是否DHE替换方法
        bool bIsDheAdded;                     // 是否DHE新增方法
        // 版本 3 新增：是否变参方法（params object[]），运行时需特殊处理参数提取
        bool bIsVarArg;                       // 是否变参方法
        // 版本 3 新增：返回类型大小（字节），0 表示无返回值或非 struct 返回值，>0 表示 struct 返回值大小
        int32_t ReturnTypeSize;               // 返回类型大小
        TArray<FIrpExHandler> ExHandlers;     // 异常处理表
    };

    /**
     * IR 字段定义，编译期字段元数据
     * 对应C#的FieldDefinition和IL2CPP的FieldInfo
     * 版本 4 新增：Size 和 Alignment 参与序列化，运行时可直接使用编译期计算的精确布局
     */
    struct FIrpFieldDefinition
    {
        int32_t FieldIndex;                   // 字段索引
        int32_t NameStringRef;                // 字段名字符串引用
        int32_t DeclaringTypeIndex;           // 声明类型索引
        int32_t FieldTypeIndex;               // 字段类型索引
        int32_t Offset;                       // 字段偏移（字节）
        uint32_t Flags;                       // 字段标志（对应System.Reflection.FieldAttributes）
        bool bIsStatic;                       // 是否静态字段
        bool bIsLiteral;                      // 是否常量字段
        // 编译期字段布局信息（版本 4 起参与序列化，运行时可直接使用）
        int32_t Size;                         // 字段大小（字节），用于精确计算字段偏移
        int32_t Alignment;                    // 字段对齐要求（字节），用于满足 ABI 对齐约束

        /** 默认构造函数 */
        FIrpFieldDefinition()
            : FieldIndex(0)
            , NameStringRef(0)
            , DeclaringTypeIndex(-1)
            , FieldTypeIndex(0)
            , Offset(0)
            , Flags(0)
            , bIsStatic(false)
            , bIsLiteral(false)
            , Size(static_cast<int32_t>(sizeof(void*)))
            , Alignment(static_cast<int32_t>(sizeof(void*)))
        {
        }
    };

    /**
     * AOT方法引用信息，用于DHE桥接
     * 记录热更新DLL中引用的AOT方法，运行时通过此信息找到对应的IL2CPP函数指针
     */
    struct FIrpAotMethodRef
    {
        int32_t MethodNameStringRef;          // AOT方法名字符串引用
        int32_t TypeNameStringRef;            // AOT类型名字符串引用
        int32_t TypeNamespaceStringRef;       // AOT类型命名空间字符串引用
        int32_t MethodSignatureRef;           // 方法签名字符串引用
        uint32_t MethodToken;                 // AOT方法的MetadataToken
        bool bIsVirtual;                      // 是否虚方法
        bool bIsStatic;                       // 是否静态方法
    };

    /**
     * 编译上下文，持有整个编译过程中的全局状态
     * 包含类型定义、方法定义、字段定义、字符串表等
     */
    struct FIrpCompileContext
    {
        TArray<FIrpTypeDefinition> TypeDefs;       // 类型定义列表
        TArray<FIrpMethodDefinition> MethodDefs;   // 方法定义列表
        TArray<FIrpFieldDefinition> FieldDefs;     // 字段定义列表
        TArray<FIrpMethod> IrMethods;              // IR方法体列表
        TArray<FString> StringTable;               // 字符串表
        TArray<FIrpAotMethodRef> AotMethodRefs;    // AOT方法引用列表（DHE用）
        TMap<FString, int32_t> StringToIndex;      // 字符串→索引映射（去重用）
        uint64_t AotSignatureHash;                 // AOT签名哈希（DHE用）
        bool bDheMode;                             // 是否DHE模式

        /** PE元数据解析器指针（非拥有，由编译管线设置） */
        FPeMetadataParser* MetadataParser = nullptr;

        /** 程序集解析器指针（非拥有，由编译管线设置） */
        FAssemblyResolver* AssemblyResolverPtr = nullptr;

        /** 签名解析器指针（非拥有，由编译管线设置） */
        FSignatureParser* SignatureParserPtr = nullptr;

        /** 查找或添加字符串到字符串表，返回索引 */
        int32_t FindOrAddString(const FString& Str)
        {
            auto It = StringToIndex.find(Str);
            if (It != StringToIndex.end())
            {
                return It->second;
            }
            int32_t Index = static_cast<int32_t>(StringTable.size());
            StringTable.push_back(Str);
            StringToIndex[Str] = Index;
            return Index;
        }
    };

} // namespace ir2cpp

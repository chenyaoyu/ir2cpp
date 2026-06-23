#pragma once

#include "IrPlatform.h"

namespace ir2cpp
{

    /** PE DOS头魔数 "MZ" */
    constexpr uint16_t PE_DOS_MAGIC = 0x5A4D;

    /** PE签名 "PE\0\0" */
    constexpr uint32_t PE_SIGNATURE = 0x00004550;

    /** CLI元数据头魔数 "BSJB" */
    constexpr uint32_t CLI_METADATA_MAGIC = 0x424A5342;

    /** PE/COFF可选头魔术号（PE32） */
    constexpr uint16_t PE_OPTIONAL_MAGIC_PE32 = 0x10B;

    /** PE/COFF可选头魔术号（PE32+） */
    constexpr uint16_t PE_OPTIONAL_MAGIC_PE32PLUS = 0x20B;

    /** CLI数据目录索引（在Optional Header的DataDirectory中） */
    constexpr int32_t CLI_DATA_DIRECTORY_INDEX = 14;

    /** 元数据表最大数量 */
    constexpr int32_t MAX_METADATA_TABLES = 64;

    /** 方法体Tiny格式标志 */
    constexpr uint8_t METHOD_TINY_FORMAT = 0x02;

    /** 方法体Fat格式标志 */
    constexpr uint8_t METHOD_FAT_FORMAT = 0x03;

    /** 方法体Fat格式MoreSects标志 */
    constexpr uint8_t METHOD_FAT_MORE_SECTS = 0x08;

    /** 方法体Fat格式InitLocals标志 */
    constexpr uint8_t METHOD_FAT_INIT_LOCALS = 0x10;

    /**
     * PE DOS头结构
     * 位于PE文件起始位置，包含MZ签名和PE头偏移
     */
    struct FPeDosHeader
    {
        uint16_t e_magic;          // MZ签名
        uint16_t e_cblp;           // 最后一页字节数
        uint16_t e_cp;             // 页数
        uint16_t e_crlc;           // 重定位项数
        uint16_t e_cparhdr;        // 段头大小（段落为单位）
        uint16_t e_minalloc;       // 最小额外段数
        uint16_t e_maxalloc;       // 最大额外段数
        uint16_t e_ss;             // 初始SS值
        uint16_t e_sp;             // 初始SP值
        uint16_t e_csum;           // 校验和
        uint16_t e_ip;             // 初始IP值
        uint16_t e_cs;             // 初始CS值
        uint16_t e_lfarlc;         // 重定位表偏移
        uint16_t e_ovno;           // 覆盖号
        uint16_t e_res[4];         // 保留
        uint16_t e_oemid;          // OEM标识符
        uint16_t e_oeminfo;        // OEM信息
        uint16_t e_res2[10];       // 保留
        int32_t  e_lfanew;         // PE头偏移（关键字段）
    };

    /**
     * PE COFF头结构
     * 描述目标机器类型和节的数量
     */
    struct FPeCoffHeader
    {
        uint16_t Machine;              // 机器类型（0x14C=i386, 0x8664=AMD64）
        uint16_t NumberOfSections;     // 节数量
        uint32_t TimeDateStamp;        // 时间戳
        uint32_t PointerToSymbolTable; // 符号表偏移
        uint32_t NumberOfSymbols;      // 符号数量
        uint16_t SizeOfOptionalHeader; // 可选头大小
        uint16_t Characteristics;      // 文件特征
    };

    /**
     * PE可选头结构（PE32和PE32+共用，关键字段）
     * 包含映像基地址、节对齐、数据目录等
     */
    struct FPeOptionalHeader
    {
        uint16_t Magic;                    // 魔术号（PE32或PE32+）
        uint8_t  MajorLinkerVersion;       // 链接器主版本号
        uint8_t  MinorLinkerVersion;       // 链接器副版本号
        uint32_t SizeOfCode;               // 代码段大小
        uint32_t SizeOfInitializedData;    // 已初始化数据大小
        uint32_t SizeOfUninitializedData;  // 未初始化数据大小
        uint32_t AddressOfEntryPoint;      // 入口点RVA
        uint32_t BaseOfCode;               // 代码段基地址RVA
        uint32_t BaseOfData;               // 数据段基地址RVA（仅PE32）
        uint64_t ImageBase;                // 映像基地址
        uint32_t SectionAlignment;         // 节对齐
        uint32_t FileAlignment;            // 文件对齐
        uint16_t MajorOperatingSystemVersion; // 操作系统主版本号
        uint16_t MinorOperatingSystemVersion; // 操作系统副版本号
        uint16_t MajorImageVersion;        // 映像主版本号
        uint16_t MinorImageVersion;        // 映像副版本号
        uint16_t MajorSubsystemVersion;    // 子系统主版本号
        uint16_t MinorSubsystemVersion;    // 子系统副版本号
        uint32_t Win32VersionValue;        // Win32版本值
        uint32_t SizeOfImage;              // 映像大小
        uint32_t SizeOfHeaders;            // 头大小
        uint32_t CheckSum;                 // 校验和
        uint16_t Subsystem;                // 子系统
        uint16_t DllCharacteristics;       // DLL特征
        uint64_t SizeOfStackReserve;       // 栈保留大小
        uint64_t SizeOfStackCommit;        // 栈提交大小
        uint64_t SizeOfHeapReserve;        // 堆保留大小
        uint64_t SizeOfHeapCommit;         // 堆提交大小
        uint32_t LoaderFlags;              // 加载器标志
        uint32_t NumberOfRvaAndSizes;      // 数据目录数量
        /** 数据目录（RVA+Size对），索引14为CLI头 */
        uint32_t DataDirectoryRva[16];
        uint32_t DataDirectorySize[16];
    };

    /**
     * PE节头结构
     * 描述PE文件中各节（.text, .rdata等）的布局
     */
    struct FPeSectionHeader
    {
        char     Name[8];               // 节名称（如".text"）
        uint32_t VirtualSize;            // 虚拟大小
        uint32_t VirtualAddress;         // 虚拟地址（RVA）
        uint32_t SizeOfRawData;          // 原始数据大小
        uint32_t PointerToRawData;       // 原始数据偏移（文件偏移）
        uint32_t PointerToRelocations;   // 重定位偏移
        uint32_t PointerToLinenumbers;   // 行号偏移
        uint16_t NumberOfRelocations;    // 重定位数量
        uint16_t NumberOfLinenumbers;    // 行号数量
        uint32_t Characteristics;        // 节特征
    };

    /**
     * CLI头结构（ECMA-335 II.25.3.3）
     * 位于.text节中，通过数据目录索引14定位
     * 包含元数据位置、入口点、资源等信息
     */
    struct FCliHeader
    {
        uint32_t Cb;                       // 头大小（72字节）
        uint16_t MajorRuntimeVersion;      // 运行时主版本号
        uint16_t MinorRuntimeVersion;      // 运行时副版本号
        uint32_t MetaDataRva;              // 元数据RVA
        uint32_t MetaDataSize;             // 元数据大小
        uint32_t Flags;                    // CLI标志（IL only, 32-bit required等）
        uint32_t EntryPointToken;          // 入口点token
        uint64_t ResourcesRva;             // 资源RVA（8字节，含DataDirectory对齐）
        uint64_t ResourcesSize;            // 资源大小
        uint64_t StrongNameSignatureRva;   // 强名称签名RVA
        uint64_t StrongNameSignatureSize;  // 强名称签名大小
        uint64_t CodeManagerTableRva;      // 代码管理表RVA
        uint64_t CodeManagerTableSize;     // 代码管理表大小
        uint64_t VTableFixupsRva;          // VTable修复RVA
        uint64_t VTableFixupsSize;         // VTable修复大小
        uint64_t ExportAddressTableJumpsRva;   // 导出地址表跳转RVA
        uint64_t ExportAddressTableJumpsSize;  // 导出地址表跳转大小
        uint64_t ManagedNativeHeaderRva;   // 托管本地头RVA
        uint64_t ManagedNativeHeaderSize;  // 托管本地头大小
    };

    /**
     * CLI元数据头结构（ECMA-335 II.24.2.1）
     * 以"BSJB"魔数开头，包含版本字符串和流数量
     */
    struct FMetadataHeader
    {
        uint32_t Signature;           // 签名（0x424A5342 "BSJB"）
        uint16_t MajorVersion;        // 主版本号
        uint16_t MinorVersion;        // 副版本号
        uint32_t Reserved;            // 保留
        int32_t  VersionStringLength; // 版本字符串长度（含填充）
        FString  VersionString;       // 版本字符串
        uint16_t Flags;               // 标志
        uint16_t NumberOfStreams;      // 流数量
    };

    /**
     * CLI流头结构（ECMA-335 II.24.2.2）
     * 描述元数据中各流（#~, #Strings, #Blob, #GUID, #US）的偏移和大小
     */
    struct FStreamHeader
    {
        int32_t  Offset;    // 流偏移（相对于元数据头起始）
        int32_t  Size;      // 流大小
        FString  Name;      // 流名称（如"#~", "#Strings"等）
    };

    /**
     * ModuleDef表行结构（ECMA-335 II.22.30）
     * 当前模块的定义信息
     */
    struct FModuleDefRow
    {
        int32_t Generation;      // 生成号
        int32_t NameIndex;       // 模块名索引（#Strings）
        int32_t MvidIndex;       // Mvid索引（#GUID）
        int32_t EncIdIndex;      // EncId索引（#GUID）
        int32_t EncBaseIdIndex;  // EncBaseId索引（#GUID）
    };

    /**
     * TypeRef表行结构（ECMA-335 II.22.38）
     * 引用其他程序集中的类型
     */
    struct FTypeRefRow
    {
        int32_t ResolutionScopeIndex;  // 解析作用域索引（编码索引）
        int32_t TypeNameIndex;         // 类型名索引（#Strings）
        int32_t TypeNamespaceIndex;    // 类型命名空间索引（#Strings）
    };

    /**
     * TypeDef表行结构（ECMA-335 II.22.37）
     * 当前程序集中定义的类型
     */
    struct FTypeDefRow
    {
        int32_t Flags;              // 类型标志（TypeAttributes）
        int32_t TypeNameIndex;      // 类型名索引（#Strings）
        int32_t TypeNamespaceIndex; // 类型命名空间索引（#Strings）
        int32_t ExtendsIndex;       // 父类型索引（编码索引TypeDefOrRef）
        int32_t FieldListIndex;     // 字段列表起始索引（FieldDef表）
        int32_t MethodListIndex;    // 方法列表起始索引（MethodDef表）
    };

    /**
     * FieldDef表行结构（ECMA-335 II.22.15）
     * 类型中定义的字段
     */
    struct FFieldDefRow
    {
        int32_t Flags;           // 字段标志（FieldAttributes）
        int32_t NameIndex;       // 字段名索引（#Strings）
        int32_t SignatureIndex;  // 字段签名索引（#Blob）
    };

    /**
     * MethodDef表行结构（ECMA-335 II.22.26）
     * 类型中定义的方法
     */
    struct FMethodDefRow
    {
        int32_t Rva;             // 方法体RVA（0表示无方法体，如抽象方法）
        int32_t ImplFlags;       // 实现标志（MethodImplAttributes）
        int32_t Flags;           // 方法标志（MethodAttributes）
        int32_t NameIndex;       // 方法名索引（#Strings）
        int32_t SignatureIndex;  // 方法签名索引（#Blob）
        int32_t ParamListIndex;  // 参数列表起始索引（ParamDef表）
    };

    /**
     * ParamDef表行结构（ECMA-335 II.22.33）
     * 方法的参数定义
     */
    struct FParamDefRow
    {
        int32_t Flags;       // 参数标志（ParamAttributes）
        int32_t Sequence;    // 序列号（0=返回值，1=第1个参数...）
        int32_t NameIndex;   // 参数名索引（#Strings）
    };

    /**
     * InterfaceImpl表行结构（ECMA-335 II.22.23）
     * 类型实现的接口
     */
    struct FInterfaceImplRow
    {
        int32_t ClassIndex;      // 类型定义索引（TypeDef表）
        int32_t InterfaceIndex;  // 接口类型索引（编码索引TypeDefOrRef）
    };

    /**
     * MemberRef表行结构（ECMA-335 II.22.25）
     * 引用其他程序集中的成员（方法或字段）
     */
    struct FMemberRefRow
    {
        int32_t ClassIndex;       // 声明类型索引（编码索引MemberRefParent）
        int32_t NameIndex;        // 成员名索引（#Strings）
        int32_t SignatureIndex;   // 成员签名索引（#Blob）
    };

    /**
     * Constant表行结构（ECMA-335 II.22.9）
     * 字段/参数/属性的常量值
     */
    struct FConstantRow
    {
        int32_t Type;     // 常量类型
        int32_t ParentIndex;  // 父索引（编码索引HasConstant）
        int32_t ValueIndex;   // 值索引（#Blob）
    };

    /**
     * CustomAttribute表行结构（ECMA-335 II.22.10）
     * 自定义属性
     */
    struct FCustomAttributeRow
    {
        int32_t ParentIndex;    // 父索引（编码索引HasCustomAttribute）
        int32_t TypeIndex;      // 类型索引（编码索引CustomAttributeType）
        int32_t ValueIndex;     // 值索引（#Blob）
    };

    /**
     * FieldMarshal表行结构（ECMA-335 II.22.17）
     * 字段/参数的非托管封送信息
     */
    struct FFieldMarshalRow
    {
        int32_t ParentIndex;       // 父索引（编码索引HasFieldMarshal）
        int32_t NativeTypeIndex;   // 本地类型索引（#Blob）
    };

    /**
     * DeclSecurity表行结构（ECMA-335 II.22.11）
     * 声明性安全属性
     */
    struct FDeclSecurityRow
    {
        int32_t Action;            // 安全动作
        int32_t ParentIndex;       // 父索引（编码索引HasDeclSecurity）
        int32_t PermissionSetIndex; // 权限集索引（#Blob）
    };

    /**
     * ClassLayout表行结构（ECMA-335 II.22.8）
     * 类的内存布局信息
     */
    struct FClassLayoutRow
    {
        int32_t PackingSize;      // 打包大小
        int32_t ClassSize;        // 类大小
        int32_t ParentIndex;      // 父索引（TypeDef表）
    };

    /**
     * FieldLayout表行结构（ECMA-335 II.22.16）
     * 字段的偏移量
     */
    struct FFieldLayoutRow
    {
        int32_t Offset;           // 字段偏移
        int32_t FieldIndex;       // 字段索引（FieldDef表）
    };

    /**
     * StandAloneSig表行结构（ECMA-335 II.22.36）
     * 独立签名（包括LocalVarSig）
     */
    struct FStandAloneSigRow
    {
        int32_t SignatureIndex;   // 签名索引（#Blob）
    };

    /**
     * EventMap表行结构（ECMA-335 II.22.12）
     * 类型到事件的映射
     */
    struct FEventMapRow
    {
        int32_t ParentIndex;       // 类型索引（TypeDef表）
        int32_t EventListIndex;    // 事件列表起始索引（EventDef表）
    };

    /**
     * EventDef表行结构（ECMA-335 II.22.13）
     * 事件定义
     */
    struct FEventDefRow
    {
        int32_t EventFlags;       // 事件标志
        int32_t NameIndex;        // 事件名索引（#Strings）
        int32_t EventTypeIndex;   // 事件类型索引（编码索引TypeDefOrRef）
    };

    /**
     * PropertyMap表行结构（ECMA-335 II.22.34）
     * 类型到属性的映射
     */
    struct FPropertyMapRow
    {
        int32_t ParentIndex;          // 类型索引（TypeDef表）
        int32_t PropertyListIndex;    // 属性列表起始索引（PropertyDef表）
    };

    /**
     * PropertyDef表行结构（ECMA-335 II.22.35）
     * 属性定义
     */
    struct FPropertyDefRow
    {
        int32_t Flags;            // 属性标志
        int32_t NameIndex;        // 属性名索引（#Strings）
        int32_t TypeIndex;        // 属性类型索引（#Blob）
    };

    /**
     * MethodSemantics表行结构（ECMA-335 II.22.28）
     * 方法与属性/事件的关联
     */
    struct FMethodSemanticsRow
    {
        int32_t Semantics;        // 语义标志（Getter/Setter等）
        int32_t MethodIndex;      // 方法索引（MethodDef表）
        int32_t AssociationIndex; // 关联索引（编码索引HasSemantics）
    };

    /**
     * MethodImpl表行结构（ECMA-335 II.22.27）
     * 方法实现覆盖
     */
    struct FMethodImplRow
    {
        int32_t ClassIndex;          // 类型索引（TypeDef表）
        int32_t MethodBodyIndex;     // 方法体索引（编码索引MethodDefOrRef）
        int32_t MethodDeclarationIndex; // 方法声明索引（编码索引MethodDefOrRef）
    };

    /**
     * ModuleRef表行结构（ECMA-335 II.22.31）
     * 外部模块引用
     */
    struct FModuleRefRow
    {
        int32_t NameIndex;       // 模块名索引（#Strings）
    };

    /**
     * TypeSpec表行结构（ECMA-335 II.22.39）
     * 复杂类型签名（泛型实例化、数组等）
     */
    struct FTypeSpecRow
    {
        int32_t SignatureIndex;  // 类型签名索引（#Blob）
    };

    /**
     * ImplMap表行结构（ECMA-335 II.22.22）
     * P/Invoke映射信息
     */
    struct FImplMapRow
    {
        int32_t MappingFlags;    // 映射标志
        int32_t MemberForwardedIndex; // 成员索引（编码索引MemberForwarded）
        int32_t ImportNameIndex; // 导入名索引（#Strings）
        int32_t ImportScopeIndex; // 导入作用域索引（ModuleRef表）
    };

    /**
     * FieldRVA表行结构（ECMA-335 II.22.18）
     * 字段的初始值RVA
     */
    struct FFieldRvaRow
    {
        int32_t Rva;             // 字段数据RVA
        int32_t FieldIndex;      // 字段索引（FieldDef表）
    };

    /**
     * AssemblyDef表行结构（ECMA-335 II.22.2）
     * 当前程序集定义
     */
    struct FAssemblyDefRow
    {
        int32_t HashAlgId;              // 哈希算法ID
        int16_t MajorVersion;           // 主版本号
        int16_t MinorVersion;           // 副版本号
        int16_t BuildNumber;            // 构建号
        int16_t RevisionNumber;         // 修订号
        int32_t Flags;                  // 程序集标志
        int32_t PublicKeyIndex;         // 公钥索引（#Blob）
        int32_t NameIndex;              // 程序集名索引（#Strings）
        int32_t CultureIndex;           // 区域性索引（#Strings）
    };

    /**
     * AssemblyRef表行结构（ECMA-335 II.22.5）
     * 引用的程序集
     */
    struct FAssemblyRefRow
    {
        int16_t MajorVersion;           // 主版本号
        int16_t MinorVersion;           // 副版本号
        int16_t BuildNumber;            // 构建号
        int16_t RevisionNumber;         // 修订号
        int32_t Flags;                  // 程序集标志
        int32_t PublicKeyOrTokenIndex;  // 公钥或令牌索引（#Blob）
        int32_t NameIndex;              // 程序集名索引（#Strings）
        int32_t CultureIndex;           // 区域性索引（#Strings）
        int32_t HashValueIndex;         // 哈希值索引（#Blob）
    };

    /**
     * GenericParam表行结构（ECMA-335 II.22.20）
     * 泛型参数定义
     */
    struct FGenericParamRow
    {
        int32_t Number;       // 泛型参数编号
        int32_t Flags;        // 泛型参数标志
        int32_t OwnerIndex;   // 所有者索引（编码索引TypeOrMethodDef）
        int32_t NameIndex;    // 参数名索引（#Strings）
    };

    /**
     * MethodSpec表行结构（ECMA-335 II.22.29）
     * 泛型方法实例化
     */
    struct FMethodSpecRow
    {
        int32_t MethodIndex;          // 方法索引（编码索引MethodDefOrRef）
        int32_t InstantiationIndex;   // 实例化签名索引（#Blob）
    };

    /**
     * GenericParamConstraint表行结构（ECMA-335 II.22.21）
     * 泛型参数约束
     */
    struct FGenericParamConstraintRow
    {
        int32_t OwnerIndex;       // 所有者索引（GenericParam表）
        int32_t ConstraintIndex;  // 约束类型索引（编码索引TypeDefOrRef）
    };

    /**
     * 编码索引类型枚举
     * 用于解析#~流中的编码索引
     * 每种编码索引由多个表组成，使用指定位数作为标签
     */
    enum class ECodedIndexKind : int32_t
    {
        TypeDefOrRef,       // TypeDef(0), TypeRef(1), TypeSpec(2) - 2位标签
        HasConstant,        // Field(0), Param(1), Property(2) - 2位标签
        HasCustomAttribute, // 方法(0), 字段(1), TypeRef(2), TypeDef(3)等 - 5位标签
        HasFieldMarshal,    // Field(0), Param(1) - 1位标签
        HasDeclSecurity,    // TypeDef(0), Method(1), Assembly(2) - 2位标签
        MemberRefParent,    // TypeDef(0), TypeRef(1), ModuleRef(2), Method(3), TypeSpec(4) - 3位标签
        HasSemantics,       // Event(0), Property(1) - 1位标签
        MethodDefOrRef,     // Method(0), MemberRef(1) - 1位标签
        MemberForwarded,    // Field(0), Method(1) - 1位标签
        Implementation,     // File(0), AssemblyRef(1), ExportedType(2) - 2位标签
        CustomAttributeType,// 未使用(0), 未使用(1), Method(2), MemberRef(3), 未使用(4) - 3位标签
        ResolutionScope,    // Module(0), ModuleRef(1), AssemblyRef(2), TypeRef(3) - 2位标签
        TypeOrMethodDef,    // TypeDef(0), MethodDef(1) - 1位标签
    };

    /**
     * PE/CLI元数据解析器
     * 读取.NET程序集DLL文件（PE/COFF格式），解析CLI元数据
     * 提取类型定义、方法定义、字段定义、成员引用等元数据信息
     * 遵循ECMA-335规范
     */
    class FPeMetadataParser
    {
    public:
        /** 构造函数 */
        FPeMetadataParser();

        /** 析构函数 */
        ~FPeMetadataParser();

        /**
         * 从文件解析.NET程序集DLL
         * @param FilePath DLL文件路径
         * @return true 表示解析成功
         */
        bool ParseFromFile(const FString& FilePath);

        /**
         * 从内存数据解析.NET程序集DLL
         * @param Data DLL文件的完整字节数据
         * @return true 表示解析成功
         */
        bool ParseFromMemory(const TArray<uint8_t>& Data);

        /** 获取类型定义列表 */
        const TArray<FTypeDefRow>& GetTypeDefs() const;

        /** 获取方法定义列表 */
        const TArray<FMethodDefRow>& GetMethodDefs() const;

        /** 获取字段定义列表 */
        const TArray<FFieldDefRow>& GetFieldDefs() const;

        /** 获取类型引用列表 */
        const TArray<FTypeRefRow>& GetTypeRefs() const;

        /** 获取成员引用列表 */
        const TArray<FMemberRefRow>& GetMemberRefs() const;

        /** 获取类型规范列表 */
        const TArray<FTypeSpecRow>& GetTypeSpecs() const;

        /** 获取方法规范列表 */
        const TArray<FMethodSpecRow>& GetMethodSpecs() const;

        /** 获取独立签名列表 */
        const TArray<FStandAloneSigRow>& GetStandAloneSigs() const;

        /** 获取泛型参数列表 */
        const TArray<FGenericParamRow>& GetGenericParams() const;

        /** 获取接口实现列表 */
        const TArray<FInterfaceImplRow>& GetInterfaceImpls() const;

        /** 获取参数定义列表 */
        const TArray<FParamDefRow>& GetParamDefs() const;

        /** 获取程序集引用列表 */
        const TArray<FAssemblyRefRow>& GetAssemblyRefs() const;

        /** 获取常量列表 */
        const TArray<FConstantRow>& GetConstants() const;

        /** 获取自定义属性列表 */
        const TArray<FCustomAttributeRow>& GetCustomAttributes() const;

        /** 获取类布局列表（ClassLayout 表，对应 StructLayout 的 Pack 和 Size） */
        const TArray<FClassLayoutRow>& GetClassLayouts() const;

        /** 获取字段布局列表（FieldLayout 表，对应 LayoutKind.Explicit 的字段偏移） */
        const TArray<FFieldLayoutRow>& GetFieldLayouts() const;

        /**
         * 从#Strings堆读取字符串
         * @param Index 字符串索引（偏移）
         * @return 字符串内容
         */
        FString GetString(int32_t Index) const;

        /**
         * 从#US堆读取用户字符串
         * @param Index 用户字符串索引（偏移）
         * @return 用户字符串内容（UTF-16转UTF-8）
         */
        FString GetUserString(int32_t Index) const;

        /**
         * 从#Blob堆读取Blob数据
         * @param Index Blob索引（偏移）
         * @return Blob字节数据
         */
        TArray<uint8_t> GetBlob(int32_t Index) const;

        /**
         * 将元数据token转换为行索引
         * token格式：高字节为表编号，低3字节为行号（1-based）
         * @param Token 元数据token
         * @return 行索引（0-based），-1表示无效
         */
        int32_t TokenToRowIndex(uint32_t Token) const;

        /**
         * 获取方法体字节码
         * 根据MethodDef的RVA读取方法体，支持Tiny和Fat格式
         * @param MethodIndex 方法定义索引（0-based）
         * @param OutBody 输出方法体字节数据
         * @return true 表示成功获取方法体
         */
        bool GetMethodBody(int32_t MethodIndex, TArray<uint8_t>& OutBody) const;

        /**
         * 解析TypeDefOrRef编码索引，解析为类型全名
         * @param TypeDefOrRefIndex 编码索引值
         * @return 类型全名（命名空间.类型名）
         */
        FString ResolveTypeName(int32_t TypeDefOrRefIndex) const;

        /**
         * 解析MemberRef，获取成员名、声明类型和签名
         * @param MemberRefIndex MemberRef行索引（0-based）
         * @param OutName 输出成员名
         * @param OutDeclaringType 输出声明类型全名
         * @param OutSignature 输出签名Blob数据
         * @return true 表示解析成功
         */
        bool ResolveMemberRef(int32_t MemberRefIndex, FString& OutName,
            FString& OutDeclaringType, TArray<uint8_t>& OutSignature) const;

        /**
         * 解析LocalVarSig Blob获取局部变量类型信息
         * @param BlobIndex Blob堆索引
         * @param OutLocalTypes 输出局部变量类型元素类型码列表
         * @return true 表示解析成功
         */
        bool ParseLocalVarSig(int32_t BlobIndex, TArray<uint8_t>& OutLocalTypes) const;

        /**
         * 解析方法签名Blob
         * @param BlobIndex Blob堆索引
         * @param OutParamTypes 输出参数类型元素类型码列表
         * @param OutReturnType 输出返回类型元素类型码
         * @return true 表示解析成功
         */
        bool ParseMethodSignature(int32_t BlobIndex, TArray<uint8_t>& OutParamTypes,
            uint8_t& OutReturnType) const;

        /**
         * 获取指定表的行数
         * @param TableIndex 表索引（0-63）
         * @return 行数，0表示表不存在
         */
        int32_t GetTableRowCount(int32_t TableIndex) const;

    private:
        /**
         * 解析PE文件头（DOS头、COFF头、可选头）
         * @return true 表示解析成功
         */
        bool ParsePeHeaders();

        /**
         * 解析PE节头
         * @return true 表示解析成功
         */
        bool ParseSectionHeaders();

        /**
         * 解析CLI头
         * 通过数据目录索引14定位CLI头
         * @return true 表示解析成功
         */
        bool ParseCliHeader();

        /**
         * 解析CLI元数据头
         * 验证BSJB魔数，读取版本字符串和流数量
         * @return true 表示解析成功
         */
        bool ParseMetadataHeader();

        /**
         * 解析流头
         * 读取各流（#~, #Strings, #Blob, #GUID, #US）的偏移和大小
         * @return true 表示解析成功
         */
        bool ParseStreamHeaders();

        /**
         * 解析元数据表
         * 读取#~流，解析表行数和行数据
         * @return true 表示解析成功
         */
        bool ParseTables();

        /**
         * 解码元数据表行数据
         * 根据ECMA-335规范解码各表的行
         * @return true 表示解码成功
         */
        bool DecodeTableRows();

        /**
         * 解码编码索引（Coded Index）
         * 编码索引由标签位和行索引组成，大小取决于引用表的最大行数
         * @param Data 字节数据
         * @param Offset 当前偏移（会被更新）
         * @param TagBits 标签位数
         * @param TableCounts 各引用表的行数数组
         * @return 解码后的编码索引值（标签+行索引）
         */
        int32_t DecodeCodedIndex(const TArray<uint8_t>& Data, int32_t& Offset,
            int32_t TagBits, const TArray<int32_t>& TableCounts) const;

        /**
         * 解码简单索引（Simple Index）
         * 大小取决于引用表的行数（2字节或4字节）
         * @param Data 字节数据
         * @param Offset 当前偏移（会被更新）
         * @param TableCount 引用表的行数
         * @return 解码后的索引值（1-based）
         */
        int32_t DecodeSimpleIndex(const TArray<uint8_t>& Data, int32_t& Offset,
            int32_t TableCount) const;

        /**
         * 解码压缩整数（ECMA-335 II.23.2）
         * 1字节：0xxxxxxx (0-127)
         * 2字节：10xxxxxx xxxxxxxx (0-16383)
         * 4字节：11xxxxxx xxxxxxxx xxxxxxxx xxxxxxxx (0-536870911)
         * @param Data 字节数据
         * @param Offset 当前偏移（会被更新）
         * @return 解码后的整数值
         */
        int32_t DecodeCompressedInt(const TArray<uint8_t>& Data, int32_t& Offset) const;

        /**
         * 解码无符号压缩整数
         * @param Data 字节数据
         * @param Offset 当前偏移（会被更新）
         * @return 解码后的无符号整数值
         */
        uint32_t DecodeCompressedUInt(const TArray<uint8_t>& Data, int32_t& Offset) const;

        /**
         * 将RVA转换为文件偏移
         * 通过节头映射表将虚拟地址转换为文件中的实际偏移
         * @param Rva 相对虚拟地址
         * @return 文件偏移，-1表示转换失败
         */
        int32_t RvaToFileOffset(int32_t Rva) const;

        /**
         * 从文件数据中读取指定偏移处的值
         * @param Offset 文件偏移
         * @return 读取的值
         */
        uint8_t  ReadUInt8(int32_t Offset) const;
        uint16_t ReadUInt16(int32_t Offset) const;
        uint32_t ReadUInt32(int32_t Offset) const;
        int32_t  ReadInt32(int32_t Offset) const;
        uint64_t ReadUInt64(int32_t Offset) const;

        /**
         * 从文件数据中读取变长索引并推进偏移
         * 根据索引大小读取2字节或4字节，同时推进Offset
         * @param Offset 文件偏移（会被更新）
         * @param IndexSize 索引大小（2或4字节）
         * @return 读取的索引值
         */
        int32_t ReadIndex(int32_t& Offset, int32_t IndexSize) const;

        /**
         * 获取编码索引引用的各表行数
         * @param Kind 编码索引类型
         * @return 各表行数数组
         */
        TArray<int32_t> GetCodedIndexTableCounts(ECodedIndexKind Kind) const;

        /**
         * 获取编码索引的标签位数
         * @param Kind 编码索引类型
         * @return 标签位数
         */
        int32_t GetCodedIndexTagBits(ECodedIndexKind Kind) const;

        /**
         * 计算编码索引的字节大小
         * @param TagBits 标签位数
         * @param TableCounts 各表行数数组
         * @return 字节大小（2或4）
         */
        int32_t CalcCodedIndexSize(int32_t TagBits, const TArray<int32_t>& TableCounts) const;

        /**
         * 计算简单索引的字节大小
         * @param TableCount 引用表的行数
         * @return 字节大小（2或4）
         */
        int32_t CalcSimpleIndexSize(int32_t TableCount) const;

        /**
         * 计算字符串索引的字节大小
         * @return 字节大小（2或4）
         */
        int32_t GetStringIndexSize() const;

        /**
         * 计算GUID索引的字节大小
         * @return 字节大小（2或4）
         */
        int32_t GetGuidIndexSize() const;

        /**
         * 计算Blob索引的字节大小
         * @return 字节大小（2或4）
         */
        int32_t GetBlobIndexSize() const;

        /** 重置所有解析状态 */
        void Reset();

    private:
        /** 文件数据 */
        TArray<uint8_t> FileData_;

        /** 元数据偏移（相对于文件起始） */
        int32_t MetadataOffset_;
        /** 元数据大小 */
        int32_t MetadataSize_;

        /** #Strings堆偏移（相对于元数据起始） */
        int32_t StringsHeapOffset_;
        /** #Strings堆大小 */
        int32_t StringsHeapSize_;

        /** #Blob堆偏移（相对于元数据起始） */
        int32_t BlobHeapOffset_;
        /** #Blob堆大小 */
        int32_t BlobHeapSize_;

        /** #GUID堆偏移（相对于元数据起始） */
        int32_t GuidHeapOffset_;
        /** #GUID堆大小 */
        int32_t GuidHeapSize_;

        /** #US堆偏移（相对于元数据起始） */
        int32_t UsHeapOffset_;
        /** #US堆大小 */
        int32_t UsHeapSize_;

        /** #~堆偏移（相对于元数据起始） */
        int32_t TablesHeapOffset_;
        /** #~堆大小 */
        int32_t TablesHeapSize_;

        /** PE DOS头 */
        FPeDosHeader DosHeader_;
        /** PE COFF头 */
        FPeCoffHeader CoffHeader_;
        /** PE可选头 */
        FPeOptionalHeader OptionalHeader_;
        /** PE节头列表 */
        TArray<FPeSectionHeader> SectionHeaders_;
        /** CLI头 */
        FCliHeader CliHeader_;

        /** 各元数据表的行数 */
        int32_t TableRowCounts_[MAX_METADATA_TABLES];
        /** 有效表位掩码（Valid字段的低64位） */
        uint64_t ValidTables_;
        /** HeapSizes标志字节 */
        uint8_t HeapSizes_;

        /** ModuleDef表 */
        TArray<FModuleDefRow> ModuleDefs_;
        /** TypeRef表 */
        TArray<FTypeRefRow> TypeRefs_;
        /** TypeDef表 */
        TArray<FTypeDefRow> TypeDefs_;
        /** FieldDef表 */
        TArray<FFieldDefRow> FieldDefs_;
        /** MethodDef表 */
        TArray<FMethodDefRow> MethodDefs_;
        /** ParamDef表 */
        TArray<FParamDefRow> ParamDefs_;
        /** InterfaceImpl表 */
        TArray<FInterfaceImplRow> InterfaceImpls_;
        /** MemberRef表 */
        TArray<FMemberRefRow> MemberRefs_;
        /** Constant表 */
        TArray<FConstantRow> Constants_;
        /** CustomAttribute表 */
        TArray<FCustomAttributeRow> CustomAttributes_;
        /** FieldMarshal表 */
        TArray<FFieldMarshalRow> FieldMarshals_;
        /** DeclSecurity表 */
        TArray<FDeclSecurityRow> DeclSecurities_;
        /** ClassLayout表 */
        TArray<FClassLayoutRow> ClassLayouts_;
        /** FieldLayout表 */
        TArray<FFieldLayoutRow> FieldLayouts_;
        /** StandAloneSig表 */
        TArray<FStandAloneSigRow> StandAloneSigs_;
        /** EventMap表 */
        TArray<FEventMapRow> EventMaps_;
        /** EventDef表 */
        TArray<FEventDefRow> EventDefs_;
        /** PropertyMap表 */
        TArray<FPropertyMapRow> PropertyMaps_;
        /** PropertyDef表 */
        TArray<FPropertyDefRow> PropertyDefs_;
        /** MethodSemantics表 */
        TArray<FMethodSemanticsRow> MethodSemantics_;
        /** MethodImpl表 */
        TArray<FMethodImplRow> MethodImpls_;
        /** ModuleRef表 */
        TArray<FModuleRefRow> ModuleRefs_;
        /** TypeSpec表 */
        TArray<FTypeSpecRow> TypeSpecs_;
        /** ImplMap表 */
        TArray<FImplMapRow> ImplMaps_;
        /** FieldRVA表 */
        TArray<FFieldRvaRow> FieldRvas_;
        /** AssemblyDef表 */
        TArray<FAssemblyDefRow> AssemblyDefs_;
        /** AssemblyRef表 */
        TArray<FAssemblyRefRow> AssemblyRefs_;
        /** GenericParam表 */
        TArray<FGenericParamRow> GenericParams_;
        /** MethodSpec表 */
        TArray<FMethodSpecRow> MethodSpecs_;
        /** GenericParamConstraint表 */
        TArray<FGenericParamConstraintRow> GenericParamConstraints_;
    };

} // namespace ir2cpp

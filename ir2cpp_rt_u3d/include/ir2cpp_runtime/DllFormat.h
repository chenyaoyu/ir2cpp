#pragma once

#include "IrPlatform.h"

namespace ir2cpp_runtime
{

    /**
     * 热更新 DLL 魔数
     * "IR2C" in little-endian，标识ir2cpp生成的热更新DLL
     */
    constexpr uint32_t IR2CPP_DLL_MAGIC = 0x32435249;

    /**
     * 热更新 DLL 版本号
     * 随格式变更递增，运行时需校验版本兼容性
     * 版本 3 变更：
     *   - FIrpMetadataSectionHeader 新增 FieldTypePool/FieldOffsetPool 两个变长池
     *   - FIrpSerializedTypeDef 新增 FieldTypeStartIndex/FieldOffsetStartIndex 和 HFA 信息
     *   - FIrpSerializedMethodDef 新增 bIsVarArg 位和 ReturnTypeSize 字段
     * 版本 4 变更：
     *   - FIrpSerializedFieldDef 新增 Size 和 Alignment 字段，运行时可直接使用编译期布局
     *   - FIrpMetadataSectionHeader 新增 FieldSizePool/FieldAlignmentPool 两个变长池
     *   - FIrpSerializedTypeDef 新增 FieldSizeStartIndex/FieldAlignmentStartIndex 和布局信息
     *     （LayoutKind/PackSize/ClassSize），支持 StructLayout 属性
     */
    constexpr uint32_t IR2CPP_DLL_VERSION = 4;

    /**
     * 热更新 DLL 文件头
     * 描述整个.ir.dll文件的布局信息
     */
    struct FIrpDllHeader
    {
        uint32_t Magic;               // 魔数 "IR2C"
        uint32_t Version;             // 版本号
        uint64_t AotSignatureHash;    // AOT 签名哈希（用于DHE差分比对）
        uint32_t MetadataOffset;      // 元数据段偏移
        uint32_t MetadataSize;        // 元数据段大小
        uint32_t IrCodeOffset;        // IR 代码段偏移
        uint32_t IrCodeSize;          // IR 代码段大小
        uint32_t StringTableOffset;   // 字符串表偏移
        uint32_t StringTableSize;     // 字符串表大小
        uint32_t TotalSize;           // 文件总大小
        uint32_t TypeDefCount;        // 类型定义数量
        uint32_t MethodDefCount;      // 方法定义数量
        uint32_t FieldDefCount;       // 字段定义数量
        uint32_t ExTableCount;        // 异常表数量
        uint32_t GenericInfoCount;    // 泛型信息数量
        uint32_t AotMethodCount;      // AOT方法数量（DHE用，记录需要桥接的AOT方法）
        uint32_t DheFlag;             // 差分混合执行标志（0=纯解释，1=DHE模式）
    };

    /**
     * 元数据段头
     * 描述元数据段内各子段的偏移位置
     * 版本 3 新增 FieldTypePool/FieldOffsetPool 两个变长池，
     * 用于存储 ValueType 的字段类型索引和字段偏移，支持 HFA 识别和 struct 参数 ABI 分类
     * 版本 4 新增 FieldSizePool/FieldAlignmentPool 两个变长池，
     * 用于存储字段大小和对齐要求，运行时可直接使用编译期精确布局
     */
    struct FIrpMetadataSectionHeader
    {
        uint32_t TypeDefsOffset;      // 类型定义数组偏移
        uint32_t MethodDefsOffset;    // 方法定义数组偏移
        uint32_t FieldDefsOffset;     // 字段定义数组偏移
        uint32_t ExTablesOffset;      // 异常表数组偏移
        uint32_t GenericInfosOffset;  // 泛型信息数组偏移
        uint32_t AotMethodsOffset;    // AOT方法桥接信息偏移（DHE用）
        uint32_t FieldIndexPoolOffset;    // 字段索引池偏移（相对于元数据段起始）
        uint32_t FieldIndexPoolCount;     // 字段索引池元素数量
        uint32_t MethodIndexPoolOffset;   // 方法索引池偏移
        uint32_t MethodIndexPoolCount;    // 方法索引池元素数量
        uint32_t InterfaceIndexPoolOffset;// 接口索引池偏移
        uint32_t InterfaceIndexPoolCount; // 接口索引池元素数量
        uint32_t GenericArgPoolOffset;    // 泛型参数池偏移
        uint32_t GenericArgPoolCount;     // 泛型参数池元素数量
        uint32_t ParamTypePoolOffset;     // 参数类型池偏移
        uint32_t ParamTypePoolCount;      // 参数类型池元素数量
        // 版本 3 新增：字段类型索引池（存储每个 ValueType 字段的类型索引，用于 HFA 识别和 ABI 分类）
        uint32_t FieldTypePoolOffset;     // 字段类型索引池偏移
        uint32_t FieldTypePoolCount;      // 字段类型索引池元素数量
        // 版本 3 新增：字段偏移池（存储每个 ValueType 字段的偏移，用于 struct 参数提取）
        uint32_t FieldOffsetPoolOffset;   // 字段偏移池偏移
        uint32_t FieldOffsetPoolCount;    // 字段偏移池元素数量
        // 版本 4 新增：字段大小池（存储每个字段的字节大小，运行时可直接使用编译期布局）
        uint32_t FieldSizePoolOffset;     // 字段大小池偏移
        uint32_t FieldSizePoolCount;      // 字段大小池元素数量
        // 版本 4 新增：字段对齐池（存储每个字段的对齐要求，运行时可直接使用编译期布局）
        uint32_t FieldAlignmentPoolOffset;// 字段对齐池偏移
        uint32_t FieldAlignmentPoolCount; // 字段对齐池元素数量
    };

    /**
     * 序列化类型定义（紧凑二进制格式）
     * 对应C#的TypeDefinition元数据
     * 版本 3 新增：
     *   - FieldTypeStartIndex/FieldOffsetStartIndex 指向 FieldTypePool/FieldOffsetPool
     *   - HFA 位域（bIsHfa + HfaElementType + HfaElementCount）用于 ARM64 ABI 分类
     * 版本 4 新增：
     *   - FieldSizeStartIndex/FieldAlignmentStartIndex 指向 FieldSizePool/FieldAlignmentPool
     *   - LayoutKind/PackSize/ClassSize 布局信息，支持 StructLayout 属性
     */
    struct FIrpSerializedTypeDef
    {
        int32_t NameStringRef;              // 类型名字符串引用
        int32_t NamespaceStringRef;         // 命名空间字符串引用
        int32_t ParentTypeIndex;            // 父类型索引
        int32_t OuterTypeIndex;             // 外层类型索引（嵌套类）
        int32_t FieldStartIndex;            // 字段起始索引
        int32_t FieldCount;                 // 字段数量
        int32_t MethodStartIndex;           // 方法起始索引
        int32_t MethodCount;                // 方法数量
        int32_t InterfaceStartIndex;        // 接口起始索引
        int32_t InterfaceCount;             // 接口数量
        int32_t GenericArgStartIndex;       // 泛型参数起始索引
        int32_t GenericArgCount;            // 泛型参数数量
        int32_t InstanceSize;               // 实例大小
        int32_t Alignment;                  // 对齐要求
        uint32_t Flags;                     // 类型标志（对应TypeAttributes）
        int32_t VirtualMethodCount;         // 虚方法数量
        // 版本 3 新增：字段类型索引池起始索引（与 FieldCount 配合从 FieldTypePool 读取字段类型）
        int32_t FieldTypeStartIndex;        // 字段类型索引池起始索引
        // 版本 3 新增：字段偏移池起始索引（与 FieldCount 配合从 FieldOffsetPool 读取字段偏移）
        int32_t FieldOffsetStartIndex;      // 字段偏移池起始索引
        // 版本 4 新增：字段大小池起始索引（与 FieldCount 配合从 FieldSizePool 读取字段大小）
        int32_t FieldSizeStartIndex;        // 字段大小池起始索引
        // 版本 4 新增：字段对齐池起始索引（与 FieldCount 配合从 FieldAlignmentPool 读取字段对齐）
        int32_t FieldAlignmentStartIndex;   // 字段对齐池起始索引
        // 版本 4 新增：StructLayout 布局信息
        int32_t PackSize;                   // 打包大小（0=默认，>0=最大对齐限制）
        int32_t ClassSize;                  // 类/结构体显式指定大小（0=不指定）
        // 位域字节 1：原有标志位 + bIsHfa
        uint8_t bIsValueType : 1;           // 是否值类型
        uint8_t bIsAbstract : 1;            // 是否抽象类
        uint8_t bIsInterface : 1;           // 是否接口
        uint8_t bIsSealed : 1;             // 是否密封类
        uint8_t bIsEnum : 1;               // 是否枚举
        uint8_t bIsDelegate : 1;           // 是否委托
        uint8_t bIsDheHotUpdate : 1;       // 是否DHE热更新类型（新增）
        uint8_t bIsHfa : 1;                // 版本 3 新增：是否 HFA（同构浮点聚合）
        // 位域字节 2：版本 3 新增 HFA 详细信息
        uint8_t HfaElementType : 2;        // HFA 元素类型（0=None,1=Float,2=Double）
        uint8_t HfaElementCount : 3;       // HFA 元素数量（1-4，0 表示无 HFA）
        uint8_t LayoutKind : 3;            // 版本 4 新增：布局种类（0=Sequential,1=Explicit,2=Auto）
    };

    /**
     * 序列化方法定义（紧凑二进制格式）
     * 对应C#的MethodDefinition元数据
     * 版本 3 新增：
     *   - bIsVarArg 位标记变参方法（如 Console.WriteLine(string, object[])）
     *   - ReturnTypeSize 字段用于 struct 返回值的缓冲区分配
     */
    struct FIrpSerializedMethodDef
    {
        int32_t NameStringRef;              // 方法名字符串引用
        int32_t DeclaringTypeIndex;         // 声明类型索引
        int32_t ReturnTypeIndex;            // 返回类型索引
        int32_t ParamTypeStartIndex;        // 参数类型起始索引
        int32_t ParamCount;                 // 参数数量
        int32_t IrCodeOffset;               // IR 代码偏移（-1 表示AOT方法）
        int32_t IrCodeSize;                 // IR 代码大小
        int32_t LocalCount;                 // 局部变量数
        int32_t RegCount;                   // 虚拟寄存器数
        int16_t Slot;                       // 虚表槽位（-1 表示非虚方法）
        uint16_t Flags;                     // 方法标志（对应MethodAttributes）
        int32_t ExHandlerStartIndex;        // 异常处理器起始索引
        int32_t ExHandlerCount;             // 异常处理器数量
        // 版本 3 新增：返回类型大小（字节），用于 struct 返回值缓冲区分配（0 表示无 struct 返回值）
        int32_t ReturnTypeSize;             // 返回类型大小
        // 位域：原有 DHE 标志 + 版本 3 新增 bIsVarArg
        uint8_t bIsDheReplaced : 1;         // 是否DHE替换方法（新增）
        uint8_t bIsDheAdded : 1;            // 是否DHE新增方法（新增）
        uint8_t bIsVarArg : 1;              // 版本 3 新增：是否变参方法（params object[]）
        uint8_t DhePadding : 5;             // 填充位
    };

    /**
     * 序列化字段定义（紧凑二进制格式）
     * 对应C#的FieldDefinition元数据
     * 版本 4 新增：Size 和 Alignment 字段，运行时可直接使用编译期精确布局
     */
    struct FIrpSerializedFieldDef
    {
        int32_t NameStringRef;              // 字段名字符串引用
        int32_t DeclaringTypeIndex;         // 声明类型索引
        int32_t FieldTypeIndex;             // 字段类型索引
        int32_t Offset;                     // 字段偏移
        uint32_t Flags;                     // 字段标志（对应FieldAttributes）
        // 版本 4 新增：字段大小和对齐要求，运行时可直接使用编译期计算的精确布局
        int32_t Size;                       // 字段大小（字节）
        int32_t Alignment;                  // 字段对齐要求（字节）
    };

    /**
     * 序列化异常处理表项
     * 对应C# IL的异常处理子句
     */
    struct FIrpSerializedExHandler
    {
        int32_t TryStart;                   // try 块起始偏移
        int32_t TryEnd;                     // try 块结束偏移
        int32_t HandlerStart;               // handler 起始偏移
        int32_t HandlerEnd;                 // handler 结束偏移
        int32_t FilterStart;                // filter 起始偏移
        int32_t CatchTypeIndex;             // catch 类型索引
        uint8_t HandlerKind;                // 处理器类型
    };

    /**
     * 序列化泛型信息
     * 对应C#的GenericParam元数据
     */
    struct FIrpSerializedGenericInfo
    {
        int32_t GenericTypeIndex;           // 泛型类型定义索引
        int32_t Arity;                      // 泛型参数数量
        int32_t ArgStartIndex;              // 参数类型起始索引
    };

    /**
     * 序列化AOT方法桥接信息（DHE用）
     * 记录热更新DLL中引用的AOT方法信息，
     * 运行时通过此信息找到对应的IL2CPP AOT函数指针
     */
    struct FIrpSerializedAotMethodRef
    {
        int32_t MethodNameStringRef;        // AOT方法名字符串引用
        int32_t TypeNameStringRef;          // AOT类型名字符串引用
        int32_t TypeNamespaceStringRef;     // AOT类型命名空间字符串引用
        int32_t MethodSignatureRef;         // 方法签名字符串引用
        uint32_t MethodToken;               // AOT方法的MetadataToken（用于精确定位）
        uint8_t bIsVirtual;                 // 是否虚方法
        uint8_t bIsStatic;                  // 是否静态方法
        uint8_t AotPadding[2];              // 填充位
    };

} // namespace ir2cpp_runtime

#pragma once

#include "CoreMinimal.h"

/**
 * 热更新 DLL 魔数
 */
constexpr uint32_t IR2CPP_DLL_MAGIC = 0x32435249;  // "IR2C" in little-endian

/**
 * 差分补丁 DLL 魔数
 */
constexpr uint32_t IR2CPP_PATCH_DLL_MAGIC = 0x50435249;  // "IRCP" in little-endian

/**
 * 热更新 DLL 版本号
 */
constexpr uint32_t IR2CPP_DLL_VERSION = 1;

/**
 * 差分补丁 DLL 版本号
 */
constexpr uint32_t IR2CPP_PATCH_DLL_VERSION = 1;

/**
 * 补丁 DLL 类型枚举，区分完整 DLL 和差分补丁 DLL
 */
enum class EIrDllPatchType : uint8_t
{
    FullDll    = 0,  // 完整 DLL，包含所有类型/方法/字段定义
    PatchDll   = 1,  // 差分补丁 DLL，仅包含变更的类型/方法/字段定义
};

/**
 * 方法执行模式枚举，用于 DHE 差分混合执行
 * 决定方法在运行时走 AOT 执行还是解释器执行
 */
enum class EIrMethodExecMode : uint8_t
{
    Aot         = 0,  // AOT 模式，方法由原生代码直接执行
    Interpreter = 1,  // 解释器模式，方法由 IR 解释器执行
    Hybrid      = 2,  // 混合模式，方法入口为 AOT，内部可切换到解释器
};

/**
 * 方法变更类型枚举，用于差分补丁中标记方法的变更状态
 */
enum class EIrMethodChangeType : uint8_t
{
    None     = 0,  // 无变更，方法与基线一致
    Added    = 1,  // 新增方法，基线中不存在
    Modified = 2,  // 已修改，方法签名或方法体发生变更
    Deleted  = 3,  // 已删除，方法在新版本中不再存在
};

/**
 * 类型变更类型枚举，用于差分补丁中标记类型的变更状态
 */
enum class EIrTypeChangeType : uint8_t
{
    None     = 0,  // 无变更，类型与基线一致
    Added    = 1,  // 新增类型，基线中不存在
    Modified = 2,  // 已修改，类型定义发生变更（字段增删改、接口变更等）
    Deleted  = 3,  // 已删除，类型在新版本中不再存在
};

/**
 * 字段变更类型枚举，用于差分补丁中标记字段的变更状态
 */
enum class EIrFieldChangeType : uint8_t
{
    None     = 0,  // 无变更，字段与基线一致
    Added    = 1,  // 新增字段，基线中不存在
    Modified = 2,  // 已修改，字段类型或偏移发生变更
    Deleted  = 3,  // 已删除，字段在新版本中不再存在
};

/**
 * 补丁签名验证模式枚举
 * 决定补丁加载时的签名验证策略
 */
enum class EIrVerificationMode : uint8_t
{
    None     = 0,  // 不验证（开发模式）
    HashOnly = 1,  // 仅哈希校验
    Hmac     = 2,  // HMAC签名验证
    Rsa      = 3,  // RSA数字签名验证
};

/**
 * 补丁签名验证结果枚举
 */
enum class EIrVerificationResult : uint8_t
{
    Valid               = 0,  // 验证通过
    InvalidSignature    = 1,  // 签名无效
    InvalidHash         = 2,  // 哈希不匹配
    AotSignatureMismatch = 3, // AOT签名不匹配
    ChainBroken         = 4,  // 补丁链断裂
    KeyNotSet           = 5,  // 密钥未设置
};

/**
 * 签名数据最大长度（字节），支持 RSA-512 或 HMAC-SHA256 截断
 */
constexpr int32_t IR2CPP_SIGNATURE_DATA_SIZE = 64;

/**
 * 内容哈希长度（字节），SHA256 哈希值
 */
constexpr int32_t IR2CPP_CONTENT_HASH_SIZE = 32;

/**
 * 热更新 DLL 文件头
 * 核心头保留基础字段，扩展字段通过ExtHeaderOffset/Size指向FIrpDllExtHeader 
 */
struct FIrpDllHeader
{
    uint32_t Magic;               // 魔数 "IR2C"
    uint32_t Version;             // 版本号
    uint64_t AotSignatureHash;    // AOT 签名哈希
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
    uint32_t GenericInfoCount;    // 泛型信息数量（含泛型实例化信息，用于泛型热更新时定位实例化记录）
    EIrDllPatchType PatchType;    // 补丁 DLL 类型标记（完整 DLL 或差分补丁 DLL）
    uint64_t BaselineVersionHash; // 基线版本哈希（差分补丁 DLL 对应的基线 DLL 签名哈希，完整 DLL 为 0）
    uint32_t ChangedMethodCount;  // 变更方法数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint32_t ChangedTypeCount;    // 变更类型数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint32_t ChangedFieldCount;   // 变更字段数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint32_t GenericMethodChangeCount; // 变更泛型方法数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint32_t GenericInstantiationCount; // 泛型实例化记录数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint8_t SignatureData[64];    // 签名数据（RSA-512 或 HMAC-SHA256 截断）
    uint8_t ContentHash[32];      // 内容 SHA256 哈希
    uint8_t VerificationMode;     // 验证模式（对应 EIrVerificationMode）
    uint32_t ExtHeaderOffset;     // 扩展头偏移（0 表示无扩展头）
    uint32_t ExtHeaderSize;       // 扩展头大小（字节，0 表示无扩展头）
};

/**
 * 热更新 DLL 扩展头
 * 包含FIrpDllHeader中提取的扩展字段，通过核心头的ExtHeaderOffset/Size定位
 * 新增字段应添加到此扩展头中，保持核心头FIrpDllHeader稳定 
 */
struct FIrpDllExtHeader
{
    uint32_t Version;             // 扩展头版本号（用于向前兼容，新增字段时递增）
    uint32_t GenericSharingOffset;      // 泛型共享信息段偏移
    uint32_t GenericSharingSize;        // 泛型共享信息段大小
    uint32_t GenericSharingCount;       // 泛型共享条目数量
    uint8_t CompressionFormat;    // 压缩格式（0=None, 1=Zlib, 2=Lz4, 3=Zstd）
    uint8_t Padding1[3];          // 填充字节，保证对齐
    uint32_t OriginalSize;        // 压缩前原始大小（0 表示未压缩）
    uint32_t DebugInfoOffset;     // 调试信息段偏移
    uint32_t DebugInfoSize;       // 调试信息段大小
    uint32_t AttributeSectionOffset;    // 特性段偏移（反射扩展，0表示无特性段）
    uint32_t AttributeSectionSize;      // 特性段大小
    uint32_t AttributeCount;            // 特性条目数量
    uint32_t EventSectionOffset;        // 事件段偏移（反射扩展，0表示无事件段）
    uint32_t EventSectionSize;          // 事件段大小
    uint32_t EventCount;                // 事件条目数量
    uint32_t PropertySectionOffset;     // 属性段偏移（反射扩展，0表示无属性段）
    uint32_t PropertySectionSize;       // 属性段大小
    uint32_t PropertyCount;             // 属性条目数量
    uint32_t ConstructorSectionOffset;  // 构造函数段偏移（反射扩展，0表示无构造函数段）
    uint32_t ConstructorSectionSize;    // 构造函数段大小
    uint32_t ConstructorCount;          // 构造函数条目数量
    uint32_t ParameterSectionOffset;    // 参数段偏移（反射扩展，0表示无参数段）
    uint32_t ParameterSectionSize;      // 参数段大小
    uint32_t ParameterCount;            // 参数条目数量
    uint32_t AotGenericInfoOffset;      // AOT泛型补充信息段偏移（0 表示无 AOT 泛型信息）
    uint32_t AotGenericInfoSize;        // AOT泛型补充信息段大小（字节）
    uint32_t AotGenericInfoCount;       // AOT泛型补充信息条目数量（含方法与类型条目总数）
};

/**
 * 序列化AOT泛型方法条目，用于 DLL 二进制格式中存储 AOT 泛型方法定义信息
 * 运行时加载 DLL 时，根据此条目注册 AOT 泛型方法，支持后续泛型方法实例化补充
 */
struct FIrpSerializedAotGenericMethodEntry
{
    int32_t GenericMethodDefIndex;      // AOT泛型方法定义索引（全局唯一）
    int32_t MethodDefIndex;             // 对应的方法定义索引（FIrpSerializedMethodDef 数组中的索引）
    int32_t MethodBodyIrOffset;         // 方法体 IR 代码偏移（-1 表示无 IR 代码，需运行时生成）
    int32_t MethodBodyIrSize;           // 方法体 IR 代码大小（字节）
    int32_t TypeParameterCount;         // 类型参数数量（方法级别泛型参数数）
    int32_t ClassGenericArgCount;       // 声明类型的类级别泛型参数数（0 表示非泛型类型上的方法）
    int32_t ConstraintStartIndex;       // 约束信息起始索引（索引到约束数组，-1 表示无约束）
    int32_t ConstraintCount;            // 约束条目数量
};

/**
 * 序列化AOT泛型类型条目，用于 DLL 二进制格式中存储 AOT 泛型类型定义信息
 * 运行时加载 DLL 时，根据此条目注册 AOT 泛型类型，支持后续泛型类型实例化补充
 */
struct FIrpSerializedAotGenericTypeEntry
{
    int32_t GenericTypeDefIndex;        // AOT泛型类型定义索引（全局唯一）
    int32_t TypeDefIndex;               // 对应的类型定义索引（FIrpSerializedTypeDef 数组中的索引）
    int32_t FieldLayoutStartIndex;      // 字段布局信息起始索引（索引到字段布局数组）
    int32_t FieldLayoutCount;           // 字段布局条目数量
    int32_t TypeParameterCount;         // 类型参数数量（类级别泛型参数数）
    int32_t InstanceSize;               // 实例大小（字节，泛型实例化前的模板大小）
    int32_t Alignment;                  // 对齐要求
    int32_t ConstraintStartIndex;       // 约束信息起始索引（索引到约束数组，-1 表示无约束）
    int32_t ConstraintCount;            // 约束条目数量
};

/**
 * 元数据段头
 */
struct FIrpMetadataSectionHeader
{
    uint32_t TypeDefsOffset;      // 类型定义数组偏移
    uint32_t MethodDefsOffset;    // 方法定义数组偏移
    uint32_t FieldDefsOffset;     // 字段定义数组偏移
    uint32_t ExTablesOffset;      // 异常表数组偏移
    uint32_t GenericInfosOffset;  // 泛型信息数组偏移
};

/**
 * 序列化类型定义（紧凑二进制格式）
 */
struct FIrpSerializedTypeDef
{
    int32_t NameStringRef;              // 类型名字符串引用
    int32_t NamespaceStringRef;         // 命名空间字符串引用
    int32_t ParentTypeIndex;            // 父类型索引
    int32_t OuterTypeIndex;             // 外层类型索引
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
    uint32_t Flags;                     // 类型标志
    int32_t VirtualMethodCount;         // 虚方法数量
    uint8_t bIsValueType : 1;           // 是否值类型
    uint8_t bIsAbstract : 1;            // 是否抽象类
    uint8_t bIsInterface : 1;           // 是否接口
    uint8_t bIsSealed : 1;             // 是否密封类
    uint8_t bIsEnum : 1;               // 是否枚举
    uint8_t bIsDelegate : 1;           // 是否委托
    uint8_t Padding : 2;               // 填充位
};

/**
 * 序列化方法定义（紧凑二进制格式）
 */
struct FIrpSerializedMethodDef
{
    int32_t NameStringRef;              // 方法名字符串引用
    int32_t DeclaringTypeIndex;         // 声明类型索引
    int32_t ReturnTypeIndex;            // 返回类型索引
    int32_t ParamTypeStartIndex;        // 参数类型起始索引
    int32_t ParamCount;                 // 参数数量
    int32_t IrCodeOffset;               // IR 代码偏移
    int32_t IrCodeSize;                 // IR 代码大小
    int32_t LocalCount;                 // 局部变量数
    int32_t RegCount;                   // 虚拟寄存器数
    int16_t Slot;                       // 虚表槽位
    uint16_t Flags;                     // 方法标志
    int32_t ExHandlerStartIndex;        // 异常处理器起始索引
    int32_t ExHandlerCount;             // 异常处理器数量
};

/**
 * 序列化字段定义（紧凑二进制格式）
 */
struct FIrpSerializedFieldDef
{
    int32_t NameStringRef;              // 字段名字符串引用
    int32_t DeclaringTypeIndex;         // 声明类型索引
    int32_t FieldTypeIndex;             // 字段类型索引
    int32_t Offset;                     // 字段偏移
    uint32_t Flags;                     // 字段标志
};

/**
 * 序列化异常处理表项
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
 */
struct FIrpSerializedGenericInfo
{
    int32_t GenericTypeIndex;           // 泛型类型定义索引
    int32_t Arity;                      // 泛型参数数量
    int32_t ArgStartIndex;              // 参数类型起始索引
};

/**
 * 序列化方法变更记录，用于差分补丁 DLL 中标记每个方法的变更状态和执行模式
 */
struct FIrpSerializedMethodChangeEntry
{
    int32_t MethodIndex;                // 方法索引（对应完整 DLL 中的方法定义索引）
    EIrMethodChangeType ChangeType;     // 方法变更类型
    EIrMethodExecMode ExecMode;         // 方法执行模式
};

/**
 * 序列化类型变更记录，用于差分补丁 DLL 中标记每个类型的变更状态
 */
struct FIrpSerializedTypeChangeEntry
{
    int32_t TypeIndex;                  // 类型索引（对应完整 DLL 中的类型定义索引）
    EIrTypeChangeType ChangeType;       // 类型变更类型
};

/**
 * 序列化字段变更记录，用于差分补丁 DLL 中标记每个字段的变更状态
 */
struct FIrpSerializedFieldChangeEntry
{
    int32_t FieldIndex;                 // 字段索引（对应完整 DLL 中的字段定义索引）
    EIrFieldChangeType ChangeType;      // 字段变更类型
};

/**
 * 序列化字段迁移信息，用于差分补丁 DLL 中描述字段从旧布局到新布局的迁移映射
 * 当类型布局发生变化时，记录每个字段的旧偏移和新偏移，供运行时对象迁移使用
 */
struct FIrpSerializedFieldMigration
{
    int32_t FieldNameStringRef;         // 字段名字符串引用
    int32_t OldOffset;                  // 旧布局中的偏移（字节），-1 表示新增字段
    int32_t NewOffset;                  // 新布局中的偏移（字节），-1 表示删除字段
    int32_t FieldSize;                  // 字段大小（字节）
    int32_t FieldTypeIndex;             // 字段类型索引
    EIrFieldChangeType ChangeType;      // 字段变更类型
    uint8_t bIsReference;               // 是否为引用类型（用于GC更新）
    uint8_t bIsValueType;               // 是否为值类型
};

/**
 * 序列化类型迁移信息，用于差分补丁 DLL 中描述类型从旧布局到新布局的完整迁移方案
 * 包含类型布局变化信息和字段迁移列表，供运行时创建迁移计划并执行对象迁移
 */
struct FIrpSerializedTypeMigration
{
    int32_t TypeNameStringRef;          // 类型名字符串引用
    int32_t OldInstanceSize;            // 旧实例大小（字节）
    int32_t NewInstanceSize;            // 新实例大小（字节）
    int32_t OldAlignment;               // 旧对齐要求
    int32_t NewAlignment;               // 新对齐要求
    int32_t FieldMigrationCount;        // 字段迁移条目数量
    int32_t FieldMigrationStartIndex;   // 字段迁移列表起始索引（索引到 FIrpSerializedFieldMigration 数组）
    EIrTypeChangeType ChangeType;       // 类型变更类型
    int32_t TypeDefIndex;               // 补丁中的类型定义索引（Modified/Added 时有效，-1 表示 Deleted）
    int32_t OriginalTypeDefIndex;       // 基线中的原始类型定义索引（Modified/Deleted 时有效，-1 表示 Added）
};

/**
 * 类型变更条目（运行时格式）
 * 描述补丁中一个类型相对于基线版本的变更信息
 */
struct FIrTypeChangeEntry
{
    int32_t TypeNameStringRef;          // 类型名字符串引用
    int32_t NamespaceStringRef;         // 命名空间字符串引用
    EIrTypeChangeType ChangeType;       // 变更类型
    int32_t TypeDefIndex;               // 补丁中的类型定义索引（Added/Modified 时有效，-1 表示 Deleted）
    int32_t OriginalTypeDefIndex;       // 基线中的原始类型定义索引（Modified/Deleted 时有效，-1 表示 Added）
};

/**
 * 差分补丁 DLL 文件头
 * 与完整 DLL 格式兼容，但仅包含变更方法
 */
struct FIrPatchDllHeader
{
    uint32_t Magic;                     // 魔数 "IRCP"（IR2CPP Patch）
    uint32_t Version;                   // 版本号
    uint64_t BaselineHash;              // 基线版本哈希（用于校验补丁兼容性）
    uint64_t AotSignatureHash;          // AOT 签名哈希
    uint32_t MetadataOffset;            // 元数据段偏移
    uint32_t MetadataSize;              // 元数据段大小
    uint32_t IrCodeOffset;              // IR 代码段偏移
    uint32_t IrCodeSize;                // IR 代码段大小
    uint32_t StringTableOffset;         // 字符串表偏移
    uint32_t StringTableSize;           // 字符串表大小
    uint32_t MethodChangeListOffset;    // 方法变更列表偏移
    uint32_t MethodChangeListSize;      // 方法变更列表大小
    uint32_t TotalSize;                 // 文件总大小
    uint32_t TypeDefCount;              // 类型定义数量（仅包含有变更的类型）
    uint32_t MethodDefCount;            // 方法定义数量（仅包含变更的方法）
    uint32_t FieldDefCount;             // 字段定义数量
    uint32_t ExTableCount;              // 异常表数量
    uint32_t GenericInfoCount;          // 泛型信息数量
    uint32_t MethodChangeCount;         // 方法变更条目数量
    uint32_t TypeChangeListOffset;      // 类型变更列表偏移
    uint32_t TypeChangeListSize;        // 类型变更列表大小
    uint32_t TypeChangeCount;           // 类型变更条目数量
    uint32_t TypeMigrationOffset;       // 类型迁移信息段偏移
    uint32_t TypeMigrationSize;         // 类型迁移信息段大小
    uint32_t TypeMigrationCount;        // 类型迁移条目数量
    uint32_t FieldMigrationOffset;      // 字段迁移信息段偏移
    uint32_t FieldMigrationSize;        // 字段迁移信息段大小
    uint32_t FieldMigrationCount;       // 字段迁移条目数量
    uint64_t BasePatchVersion;          // 基补丁版本号（用于多层补丁叠加，0 表示基于原始基线）
    uint8_t SignatureData[64];          // 签名数据（RSA-512 或 HMAC-SHA256 截断）
    uint8_t ContentHash[32];            // 内容 SHA256 哈希
    uint8_t VerificationMode;           // 验证模式（对应 EIrVerificationMode）
    uint8_t CompressionFormat;          // 压缩格式（0=None, 1=Zlib, 2=Lz4, 3=Zstd）
    uint8_t Padding1[3];                // 填充字节，保证对齐
    uint32_t OriginalSize;              // 压缩前原始大小（0 表示未压缩）
};

/**
 * 方法变更条目（运行时格式）
 * 描述补丁中一个方法相对于基线版本的变更信息
 */
struct FIrMethodChangeEntry
{
    int32_t MethodNameStringRef;        // 方法名字符串引用
    int32_t DeclaringTypeStringRef;     // 声明类型名字符串引用
    EIrMethodChangeType ChangeType;     // 变更类型
    EIrMethodExecMode ExecMode;         // 建议执行模式
    int32_t MethodDefIndex;             // 补丁中的方法定义索引（Added/Modified 时有效，-1 表示 Deleted）
    int32_t OriginalMethodDefIndex;     // 基线中的原始方法定义索引（Modified/Deleted 时有效，-1 表示 Added）
};

/**
 * 方法签名映射条目，用于运行时 AOT 与解释器之间的方法切换
 * 记录方法在 AOT 侧和解释器侧的对应关系
 */
struct FIrpMethodSignatureMapping
{
    int32_t MethodIndex;                // 方法定义索引
    EIrMethodExecMode ExecMode;         // 方法执行模式
    int32_t AotMethodIndex;             // AOT 侧方法索引（-1 表示无 AOT 对应）
    int32_t InterpreterMethodIndex;     // 解释器侧方法索引（-1 表示无解释器对应）
    uint64_t MethodSignatureHash;       // 方法签名哈希（用于运行时快速匹配）
};

/**
 * 序列化补丁链条目，用于记录补丁间的版本依赖关系
 * 每个补丁 DLL 中可嵌入一条补丁链信息，描述从基线到当前补丁的完整路径
 */
struct FIrpSerializedPatchChainEntry
{
    uint64_t PatchVersion;              // 补丁版本号
    int32_t PatchNameStringRef;         // 补丁名字符串引用
    uint64_t BasePatchVersion;          // 基补丁版本号（0 表示基于原始基线）
    uint64_t BaselineHash;              // 基线版本哈希
    uint32_t MethodChangeCount;         // 方法变更数量
    uint32_t TypeChangeCount;           // 类型变更数量
    int64_t LoadTimestamp;              // 加载时间戳（序列化时为 0，运行时填充）
};

/**
 * 泛型方法变更类型枚举，用于标记泛型方法的变更状态
 */
enum class EIrGenericMethodChangeType : uint8_t
{
    None              = 0,  // 无变更
    DefinitionChanged = 1,  // 泛型方法定义变更（方法体或签名修改）
    ConstraintChanged = 2,  // 泛型约束变更
    Added             = 3,  // 新增泛型方法定义
    Deleted           = 4,  // 删除泛型方法定义
};

/**
 * 序列化泛型方法变更记录，用于差分补丁 DLL 中标记泛型方法的变更状态
 * 当泛型方法定义发生变更时，需要为所有已实例化的版本重新生成 IR 代码
 */
struct FIrpSerializedGenericMethodChange
{
    int32_t GenericMethodDefIndex;                  // 泛型方法定义索引（基线中的方法定义索引）
    EIrGenericMethodChangeType ChangeType;          // 泛型方法变更类型
    int32_t InstantiationCount;                     // 该泛型方法已实例化的数量
    int32_t InstantiationStartIndex;                // 实例化列表起始索引（索引到 FIrpSerializedGenericInstantiation 数组）
};

/**
 * 序列化泛型实例化记录，用于差分补丁 DLL 中描述一个泛型方法的具体实例化
 * 记录泛型方法定义与具体泛型参数的对应关系，以便热更新时重新生成实例化代码
 */
struct FIrpSerializedGenericInstantiation
{
    int32_t GenericMethodDefIndex;                  // 泛型方法定义索引
    int32_t GenericArgStartIndex;                   // 泛型参数类型索引起始位置
    int32_t GenericArgCount;                        // 泛型参数数量
    int32_t InstantiatedMethodDefIndex;             // 实例化后的方法定义索引（补丁中的索引，-1 表示需运行时生成）
    int32_t IrCodeOffset;                           // 实例化方法的 IR 代码偏移（-1 表示需运行时生成）
    int32_t IrCodeSize;                             // 实例化方法的 IR 代码大小
};

/**
 * 序列化泛型共享条目，用于 DLL 二进制格式中存储共享键到规范实例化方法索引的映射
 * 运行时加载 DLL 时，根据此映射表将泛型实例化请求重定向到共享的规范实例化方法
 */
struct FIrpSerializedGenericSharingEntry
{
    int32_t GenericTypeDefIndex;                    // 泛型类型定义索引
    int32_t Arity;                                  // 泛型参数数量
    int32_t CategoryListStartIndex;                 // 分类列表起始索引（索引到 uint8 数组，0=引用类型，1=值类型，2=原始类型）
    int32_t CanonicalMethodDefIndex;                // 规范实例化方法定义索引（-1 表示无共享方法）
    int32_t CanonicalIrCodeOffset;                  // 规范实例化方法的 IR 代码偏移（-1 表示无共享代码）
    int32_t CanonicalIrCodeSize;                    // 规范实例化方法的 IR 代码大小
    int32_t InstantiationMethodCount;               // 属于此共享分组的方法数量
    int32_t InstantiationMethodStartIndex;          // 方法索引列表起始索引
};

/**
 * 泛型共享统计信息
 * 记录泛型共享机制的整体效果，用于性能分析和优化决策
 */
struct FIrGenericSharingStats
{
    /** 总实例化数（包含共享和独立的） */
    int32_t TotalInstantiations;
    /** 共享实例化数（复用了已有代码的实例化） */
    int32_t SharedInstantiations;
    /** 独立代码副本数（不可共享的实例化数量） */
    int32_t UniqueCodeCopies;
    /** 节省的代码字节数（估算值，共享实例化避免的代码量） */
    int64_t SavedCodeBytes;

    /** 默认构造函数，初始化所有计数器为零 */
    FIrGenericSharingStats()
        : TotalInstantiations(0)
        , SharedInstantiations(0)
        , UniqueCodeCopies(0)
        , SavedCodeBytes(0)
    {
    }
};

/**
 * 序列化调试行号表项，用于 IR 指令偏移到源码行号的映射
 * 每条记录表示一个 IR 指令偏移对应的源码文件行号
 */
struct FIrpSerializedDebugLineEntry
{
    int32_t IrOffset;                    // IR 指令偏移（字节）
    int32_t SourceLine;                  // 源码行号
};

/**
 * 序列化调试变量表项，用于寄存器索引到变量名的映射
 * 每条记录表示一个寄存器对应的局部变量或参数的名称和类型
 */
struct FIrpSerializedDebugVarEntry
{
    int32_t RegIndex;                    // 寄存器索引
    int32_t NameStringRef;               // 变量名字符串引用（索引到字符串表）
    int32_t TypeIndex;                   // 变量类型索引（对应 EIrTypeKind）
    uint8_t bIsParameter;                // 是否为参数（0=局部变量，1=参数）
    uint8_t Padding[3];                  // 填充字节，保证对齐
};

/**
 * 序列化方法调试信息头，每个方法对应一条
 * 包含方法的源文件信息和调试表的位置
 */
struct FIrpSerializedMethodDebugInfo
{
    int32_t MethodNameStringRef;         // 方法名字符串引用
    int32_t SourceFileStringRef;         // 源文件路径字符串引用
    int32_t LineTableStartIndex;         // 行号表起始索引（索引到 FIrpSerializedDebugLineEntry 数组）
    int32_t LineTableCount;              // 行号表条目数量
    int32_t VarTableStartIndex;          // 变量表起始索引（索引到 FIrpSerializedDebugVarEntry 数组）
    int32_t VarTableCount;               // 变量表条目数量
};

/**
 * 序列化参数条目，用于反射扩展中描述方法/构造函数参数
 * 每条记录表示一个参数的名称、类型、修饰符等信息
 */
struct FIrpSerializedParameterEntry
{
    int32_t NameStringRef;               // 参数名字符串引用
    int32_t ParameterTypeIndex;          // 参数类型索引（对应 EIrTypeKind）
    int32_t Position;                    // 参数位置索引（从0开始）
    uint16_t Flags;                      // 参数标志（对应ECMA-335 ParamAttributes）
    int64_t DefaultValue;                // 默认值（仅当bHasDefaultValue为true时有效）
    uint8_t bIsByRef;                    // 是否按引用传递（ref/out参数）
    uint8_t bIsOut;                      // 是否out参数（仅输出不输入）
    uint8_t bIsOptional;                 // 是否可选参数
    uint8_t bHasDefaultValue;            // 是否有默认值
};

/**
 * 序列化特性条目，用于反射扩展中描述自定义特性
 * 每条记录表示一个特性实例，包含特性类型、目标、属性值等信息
 */
struct FIrpSerializedAttributeEntry
{
    int32_t AttributeTypeNameStringRef;  // 特性类型名字符串引用
    int32_t AttributeTypeIndex;          // 特性类型定义索引（-1表示特性类型未加载）
    uint8_t TargetType;                  // 目标类型（对应 EIrAttributeTarget）
    int32_t TargetTypeIndex;             // 目标类型定义索引（仅当TargetType==Type时有效，-1表示无效）
    int32_t TargetMethodIndex;           // 目标方法定义索引（仅当TargetType==Method/Constructor时有效，-1表示无效）
    int32_t TargetFieldIndex;            // 目标字段定义索引（仅当TargetType==Field时有效，-1表示无效）
    int32_t TargetPropertyNameStringRef; // 目标属性名字符串引用（仅当TargetType==Property时有效，-1表示无效）
    int32_t TargetEventNameStringRef;    // 目标事件名字符串引用（仅当TargetType==Event时有效，-1表示无效）
    int32_t PropertyValueStartIndex;     // 特性属性值起始索引（索引到 FIrpSerializedAttributeKVEntry 数组）
    int32_t PropertyValueCount;          // 特性属性值数量
    int32_t FieldValueStartIndex;        // 特性字段值起始索引（索引到 FIrpSerializedAttributeKVEntry 数组）
    int32_t FieldValueCount;             // 特性字段值数量
    int32_t AttributeId;                 // 特性ID（全局唯一）
    uint16_t Flags;                      // 特性标志（对应ECMA-335 CustomAttributeFlags）
};

/**
 * 序列化特性键值对条目，用于存储特性的属性值或字段值
 * 每条记录表示一个键值对（属性名/字段名 -> 值字符串）
 */
struct FIrpSerializedAttributeKVEntry
{
    int32_t KeyStringRef;                // 键名字符串引用（属性名或字段名）
    int32_t ValueStringRef;              // 值字符串引用（值的字符串表示）
};

/**
 * 序列化事件条目，用于反射扩展中描述事件
 * 每条记录表示一个事件，包含事件处理器类型、订阅/取消订阅方法等
 */
struct FIrpSerializedEventEntry
{
    int32_t NameStringRef;               // 事件名字符串引用
    int32_t DeclaringTypeIndex;          // 声明类型索引
    int32_t EventHandlerTypeIndex;       // 事件处理器类型索引（-1表示未加载）
    int32_t AddMethodIndex;              // 订阅方法定义索引（-1表示无）
    int32_t RemoveMethodIndex;           // 取消订阅方法定义索引（-1表示无）
    int32_t RaiseMethodIndex;            // 触发方法定义索引（-1表示无）
    uint16_t Flags;                      // 事件标志（对应ECMA-335 EventAttributes）
    uint8_t bIsMulticast;                // 是否多播事件
    uint8_t Padding[3];                  // 填充字节，保证对齐
    int32_t EventId;                     // 事件ID（全局唯一）
};

/**
 * 序列化属性条目，用于反射扩展中描述属性
 * 每条记录表示一个属性，包含getter/setter方法、属性类型等
 */
struct FIrpSerializedPropertyEntry
{
    int32_t NameStringRef;               // 属性名字符串引用
    int32_t DeclaringTypeIndex;          // 声明类型索引
    int32_t PropertyTypeIndex;           // 属性类型索引（对应 EIrTypeKind）
    int32_t GetMethodIndex;              // getter方法定义索引（-1表示无）
    int32_t SetMethodIndex;              // setter方法定义索引（-1表示无）
    int32_t IndexParameterStartIndex;    // 索引参数起始索引（索引到 FIrpSerializedParameterEntry 数组）
    int32_t IndexParameterCount;         // 索引参数数量
    uint16_t Flags;                      // 属性标志（对应ECMA-335 PropertyAttributes）
    uint8_t bCanRead;                    // 是否可读
    uint8_t bCanWrite;                   // 是否可写
    uint8_t Padding[2];                  // 填充字节，保证对齐
    int32_t PropertyId;                  // 属性ID（全局唯一）
};

/**
 * 序列化构造函数条目，用于反射扩展中描述构造函数
 * 每条记录表示一个构造函数，包含参数列表、对应方法等
 */
struct FIrpSerializedConstructorEntry
{
    int32_t DeclaringTypeIndex;          // 声明类型索引
    int32_t MethodDefIndex;              // 构造函数对应的方法定义索引（.ctor方法）
    int32_t ParameterStartIndex;         // 参数起始索引（索引到 FIrpSerializedParameterEntry 数组）
    int32_t ParameterCount;              // 参数数量
    uint16_t Flags;                      // 构造函数标志（对应ECMA-335 MethodAttributes）
    uint8_t bIsStatic;                   // 是否静态构造函数（.cctor）
    uint8_t Padding[3];                  // 填充字节，保证对齐
    int32_t ConstructorId;               // 构造函数ID（全局唯一）
};

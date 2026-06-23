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
 * 热更新 DLL 文件头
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
    uint32_t GenericInfoCount;    // 泛型信息数量
    EIrDllPatchType PatchType;    // 补丁 DLL 类型标记（完整 DLL 或差分补丁 DLL）
    uint64_t BaselineVersionHash; // 基线版本哈希（差分补丁 DLL 对应的基线 DLL 签名哈希，完整 DLL 为 0）
    uint32_t ChangedMethodCount;  // 变更方法数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint32_t ChangedTypeCount;    // 变更类型数量（差分补丁 DLL 专用，完整 DLL 为 0）
    uint32_t ChangedFieldCount;   // 变更字段数量（差分补丁 DLL 专用，完整 DLL 为 0）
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

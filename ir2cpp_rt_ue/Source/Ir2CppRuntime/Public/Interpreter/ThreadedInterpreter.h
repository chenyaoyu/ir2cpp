#pragma once

#include "CoreMinimal.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "Interpreter/IrExecTypes.h"

class FIrStackFrame;
class FIrMethodDef;
class FIrMetadataContext;
class FIrCallDispatcher;
class FIrInterpreter;
class FIrInlineCacheManager;

/**
 * 解释器执行模式枚举
 * 决定解释器内部使用 switch 分发还是 threaded code 分发
 */
enum class EIrInterpMode : uint8_t
{
    Switch = 0,    // 传统 switch 分发
    Threaded = 1,  // threaded code 分发
    Auto = 2,      // 自动选择（根据平台和热点检测）
};

/**
 * 虚方法内联缓存条目
 * 缓存最近一次虚方法调用的查找结果，避免重复虚表查找
 */
struct FIrInlineCacheEntry
{
    /** 接收者的类型 ID */
    int32_t ReceiverTypeId;
    /** 缓存的方法定义指针 */
    FIrMethodDef* CachedMethod;
    /** 缓存是否有效 */
    bool bIsValid;

    /** 默认构造 */
    FIrInlineCacheEntry()
        : ReceiverTypeId(-1)
        , CachedMethod(nullptr)
        , bIsValid(false)
    {
    }
};

/**
 * 预解码指令结构
 * 方法首次执行时将字节码预解码到此结构，后续执行直接使用
 */
struct FIrPreDecodedInst
{
    /** 操作码 */
    EIrpOpcode Opcode;
    /** 预解码的指令 */
    FIrpInstruction Inst;
    /** 指令在字节码中的起始偏移 */
    uint32_t ByteOffset;
};

/**
 * Threaded Code 解释器
 * 使用函数指针数组（dispatch table）替代 switch 语句分发指令，
 * 减少分支预测失败，提高 CPU 流水线效率
 * 参考 HybridCLR 和 LuaJIT 的 threaded code 优化技术
 */
class FIrThreadedInterpreter
{
public:
    /** 指令处理函数类型 */
    typedef void(*FIrInstHandler)(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame);

    /** 构造 Threaded 解释器 */
    FIrThreadedInterpreter();
    /** 析构 Threaded 解释器 */
    ~FIrThreadedInterpreter();

    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext) { MetadataContext = InContext; }
    /** 设置调用分派器 */
    void SetCallDispatcher(FIrCallDispatcher* InDispatcher) { CallDispatcher = InDispatcher; }
    /** 设置外层解释器实例（用于异常状态访问） */
    void SetOuterInterpreter(class FIrInterpreter* InInterpreter) { OuterInterpreter = InInterpreter; }
    /** 设置内联缓存管理器（用于多态内联缓存查找） */
    void SetInlineCacheManager(FIrInlineCacheManager* InManager) { InlineCacheManagerPtr = InManager; }

    /**
     * Threaded 执行入口
     * 通过 dispatch table 分发指令，替代 switch 语句
     * @param MethodDef 方法定义
     * @param Frame 栈帧
     * @param IrCode IR 字节码指针
     * @param IrCodeSize IR 字节码大小
     * @return 执行结果
     */
    EIrExecResult ExecuteThreaded(FIrMethodDef* MethodDef, FIrStackFrame& Frame, const uint8* IrCode, uint32_t IrCodeSize);

    /** 获取当前异常状态（供指令处理函数使用） */
    FIrExceptionState& GetExceptionState() { return ExceptionState; }
    /** 获取当前异常状态（只读） */
    const FIrExceptionState& GetExceptionState() const { return ExceptionState; }

    /** 获取元数据上下文 */
    FIrMetadataContext* GetMetadataContext() const { return MetadataContext; }
    /** 获取调用分派器 */
    FIrCallDispatcher* GetCallDispatcher() const { return CallDispatcher; }
    /** 获取外层解释器 */
    class FIrInterpreter* GetOuterInterpreter() const { return OuterInterpreter; }
    /** 获取内联缓存管理器 */
    FIrInlineCacheManager* GetInlineCacheManager() const { return InlineCacheManagerPtr; }
    /** 获取当前方法定义 */
    FIrMethodDef* GetCurrentMethodDef() const { return CurrentMethodDef; }

    /** 获取虚方法内联缓存 */
    FIrInlineCacheEntry& GetInlineCache(int32_t SlotIndex);

    /** 获取或创建预解码指令数组（方法首次执行时预解码） */
    FIrPreDecodedInst* GetOrCreatePreDecoded(FIrMethodDef* MethodDef);

    /** 从字节流解码操作码 */
    static EIrpOpcode DecodeOpcode(const uint8* IrCode, uint32_t& Ip);
    /** 从字节流解码完整指令 */
    static FIrpInstruction DecodeInstruction(const uint8* IrCode, uint32_t& Ip, EIrpOpcode Opcode);
    /** 从字节流读取 int32 */
    static int32_t ReadInt32(const uint8* Data, uint32_t& Offset);
    /** 从字节流读取 int64 */
    static int64_t ReadInt64(const uint8* Data, uint32_t& Offset);
    /** 从字节流读取 float */
    static float ReadFloat(const uint8* Data, uint32_t& Offset);
    /** 从字节流读取 double */
    static double ReadDouble(const uint8* Data, uint32_t& Offset);

    /** 获取操作码在 dispatch table 中的索引 */
    static uint32_t GetOpcodeIndex(EIrpOpcode Opcode);

    /** Dispatch table（静态函数指针数组） */
    static FIrInstHandler DispatchTable[];
    /** Dispatch table 是否已初始化 */
    static bool bDispatchTableInitialized;

    /** 初始化 Dispatch Table */
    static void InitDispatchTable();

private:
    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** 调用分派器 */
    FIrCallDispatcher* CallDispatcher;
    /** 外层解释器实例（用于异常状态访问） */
    class FIrInterpreter* OuterInterpreter;
    /** 当前执行的方法定义 */
    FIrMethodDef* CurrentMethodDef;
    /** 当前异常状态 */
    FIrExceptionState ExceptionState;
    /** 虚方法内联缓存数组（按 SlotIndex 索引） */
    TMap<int32_t, FIrInlineCacheEntry> InlineCacheMap;
    /** 预解码指令缓存（按方法定义指针索引） */
    TMap<FIrMethodDef*, FIrPreDecodedInst*> PreDecodedCache;
    /** 内联缓存管理器指针（非拥有，由 HotUpdateManager 拥有） */
    FIrInlineCacheManager* InlineCacheManagerPtr;
    /** 内联缓存最大数量 */
    static constexpr int32_t MAX_INLINE_CACHE_SIZE = 256;
    /** Dispatch Table 大小（覆盖所有操作码） */
    static constexpr uint32_t DISPATCH_TABLE_SIZE = 256;
};

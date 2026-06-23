#pragma once

#include "IrPlatform.h"
#include "IrStackType.h"

namespace ir2cpp_runtime
{

    /**
     * 运行时对象头结构
     * 每个托管对象实例前缀此头部，用于类型识别、虚表查找和同步
     */
    struct FIrRuntimeObjectHeader
    {
        int32_t TypeDefIndex;    // 类型定义索引，指向元数据中的类型定义
        void* VTablePtr;         // 虚表指针，指向该类型的虚函数表
        uint32_t MonitorLock;    // 监视器锁，用于 C# lock 语句的线程同步
        int32_t RefCount;        // 引用计数，用于运行时引用跟踪（可选GC辅助）
    };

    /**
     * 委托对象内部数据布局
     * 紧跟在 FIrRuntimeObjectHeader 之后，存储委托的目标和方法信息
     * 支持单播委托和多播委托（通过链表实现）
     */
    struct FIrDelegateData
    {
        void* TargetObj;            // 目标对象（静态方法为nullptr，实例方法为this指针）
        int32_t MethodIndex;        // 方法定义索引（IR方法）
        void* AotFuncPtr;           // AOT函数指针（AOT方法，IR方法为nullptr）
        int32_t InvokeMethodIndex;  // Invoke方法的定义索引
        FIrDelegateData* Next;      // 多播委托链中的下一个委托（nullptr表示链尾）
    };

    /**
     * 运行时值联合类型
     * 表示 IR 解释器栈上的一个值，支持所有栈类型的统一存储
     */
    union FIrRuntimeValue
    {
        int32_t I4;              // 32位整数值
        int64_t I8;              // 64位整数值
        float R4;                // 32位浮点值
        double R8;               // 64位浮点值
        void* Ptr;               // 原生指针值
        void* Ref;               // 托管引用指针（ref/out 参数）
        void* Obj;               // 对象引用指针（指向 FIrRuntimeObjectHeader 之后的实例数据）
    };

    /**
     * 运行时类型标志
     * 描述运行时类型的附加属性，用于类型查找和方法调度
     * 版本 3 新增 bIsHfa 标志位，用于 ARM64 HFA struct 参数传递
     */
    struct FIrRuntimeTypeFlags
    {
        uint8_t bIsValueType : 1;       // 是否值类型
        uint8_t bIsAbstract : 1;        // 是否抽象类
        uint8_t bIsInterface : 1;       // 是否接口
        uint8_t bIsSealed : 1;          // 是否密封类
        uint8_t bIsEnum : 1;            // 是否枚举
        uint8_t bIsDelegate : 1;        // 是否委托
        uint8_t bIsDheHotUpdate : 1;    // 是否DHE热更新类型
        uint8_t bIsArray : 1;           // 是否数组类型
        // 版本 3 新增：HFA 相关标志（需要扩展到 16 位）
        uint8_t bIsHfa : 1;             // 是否 HFA（同构浮点聚合）
        uint8_t HfaElementType : 2;     // HFA 元素类型（0=None,1=Float,2=Double）
        uint8_t HfaElementCount : 3;    // HFA 元素数量（1-4，0 表示无 HFA）
        uint8_t TypePadding : 2;        // 填充位
    };

    /**
     * 运行时方法标志
     * 描述运行时方法的附加属性，用于方法调度和调用优化
     * 版本 3 新增 bIsVarArg 标志位，用于变参方法（params object[]）的参数提取
     */
    struct FIrRuntimeMethodFlags
    {
        uint8_t bIsStatic : 1;          // 是否静态方法
        uint8_t bIsVirtual : 1;         // 是否虚方法
        uint8_t bIsAbstract : 1;        // 是否抽象方法
        uint8_t bIsCtor : 1;            // 是否构造函数
        uint8_t bIsDheReplaced : 1;     // 是否DHE替换方法
        uint8_t bIsDheAdded : 1;        // 是否DHE新增方法
        uint8_t bIsInterpreted : 1;     // 是否解释执行方法（非AOT）
        uint8_t bIsVarArg : 1;          // 版本 3 新增：是否变参方法（params object[]）
    };

} // namespace ir2cpp_runtime

#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrMethodDef;

/**
 * 方法注册表
 * 运行时方法注册表，按名称/签名查找方法定义
 */
class FIrMethodRegistry
{
public:
    /** 构造函数 */
    FIrMethodRegistry();
    /** 析构函数 */
    ~FIrMethodRegistry();

    /** 注册方法定义 */
    bool RegisterMethod(FIrMethodDef* MethodDef);

    /** 注销方法定义 */
    bool UnregisterMethod(const FString& MethodName);

    /** 按方法名查找方法定义 */
    FIrMethodDef* FindByName(const FString& MethodName) const;

    /** 按方法 ID 查找方法定义 */
    FIrMethodDef* FindById(int32_t MethodId) const;

    /** 按声明类型和方法名查找方法定义 */
    TArray<FIrMethodDef*> FindByDeclaringType(const FString& TypeName) const;

    /** 获取所有已注册方法数量 */
    int32_t GetCount() const;

    /** 获取所有已注册方法 */
    const TArray<FIrMethodDef*>& GetAllMethods() const;

    /** 清空注册表 */
    void Clear();

    /** 分配下一个方法 ID */
    int32_t AllocateMethodId();

private:
    /** 方法名到方法定义映射 */
    TMap<FString, FIrMethodDef*> NameToMethod;
    /** 方法ID到方法定义映射 */
    TMap<int32_t, FIrMethodDef*> IdToMethod;
    /** 声明类型到方法列表映射 */
    TMap<FString, TArray<FIrMethodDef*>> TypeToMethods;
    /** 所有方法列表 */
    TArray<FIrMethodDef*> AllMethods;
    /** 下一个可分配的方法 ID */
    int32_t NextMethodId = 0;
    /** 注册表锁 */
    FCriticalSection RegistryLock;
};

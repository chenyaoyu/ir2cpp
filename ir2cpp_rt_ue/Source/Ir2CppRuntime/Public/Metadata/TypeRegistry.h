#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrTypeDef;

/**
 * 类型注册表
 * 运行时类型注册表，按名称/ID 索引查找类型定义
 */
class FIrTypeRegistry
{
public:
    /** 构造函数 */
    FIrTypeRegistry();
    /** 析构函数 */
    ~FIrTypeRegistry();

    /** 注册类型定义 */
    bool RegisterType(FIrTypeDef* TypeDef);

    /** 注销类型定义 */
    bool UnregisterType(const FString& TypeName);

    /** 按类型名查找类型定义 */
    FIrTypeDef* FindByName(const FString& TypeName) const;

    /** 按类型 ID 查找类型定义 */
    FIrTypeDef* FindById(int32_t TypeId) const;

    /** 按 UClass 查找对应的 IrTypeDef */
    FIrTypeDef* FindByUClass(UClass* Class) const;

    /** 获取所有已注册类型数量 */
    int32_t GetCount() const;

    /** 获取所有已注册类型 */
    const TArray<FIrTypeDef*>& GetAllTypes() const;

    /** 清空注册表 */
    void Clear();

    /** 分配下一个类型 ID */
    int32_t AllocateTypeId();

private:
    /** 类型名到类型定义映射 */
    TMap<FString, FIrTypeDef*> NameToType;
    /** 类型ID到类型定义映射 */
    TMap<int32_t, FIrTypeDef*> IdToType;
    /** UClass到类型定义映射 */
    TMap<TWeakObjectPtr<UClass>, FIrTypeDef*> UeClassToType;
    /** 所有类型列表 */
    TArray<FIrTypeDef*> AllTypes;
    /** 下一个可分配的类型 ID */
    int32_t NextTypeId = 0;
    /** 注册表锁 */
    FCriticalSection RegistryLock;
};

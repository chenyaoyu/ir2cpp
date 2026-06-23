#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeDef;
class FIrMethodDef;

/**
 * 运行时类型管理器 
 * 管理运行时类型信息，支持懒加载初始化 
 * 参考 libil2cpp Il2CppClass 的懒加载设计 
 */
class FIrRuntimeType
{
public:
    /** 构造函数 */
    FIrRuntimeType();
    /** 析构函数 */
    ~FIrRuntimeType();

    /** 初始化类型（懒加载，对应 Il2CppClass::Init） */
    static void InitializeType(FIrTypeDef* Type);

    /** 确保类型已初始化 */
    static void EnsureInitialized(FIrTypeDef* Type);

    /** 计算类型实例大小 */
    static int32_t CalculateInstanceSize(FIrTypeDef* Type);

    /** 计算字段布局 */
    static void CalculateFieldLayout(FIrTypeDef* Type);

    /** 构建虚函数表 */
    static void BuildVTable(FIrTypeDef* Type);

    /** 查找方法（按名称） */
    static FIrMethodDef* FindMethod(FIrTypeDef* Type, const FString& MethodName);

    /** 判断是否为子类 */
    static bool IsSubclassOf(FIrTypeDef* Type, const FIrTypeDef* Other);

    /** 判断是否可赋值给指定类型 */
    static bool IsAssignableTo(FIrTypeDef* Type, const FIrTypeDef* Target);
};

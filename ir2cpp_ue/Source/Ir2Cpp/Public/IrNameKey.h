#pragma once

#include "CoreMinimal.h"

/**
 * 命名键命名空间，用于生成类型/方法/字段的唯一标识字符串 
 */
namespace IrNameKey
{
    /**
     * 生成类型唯一名（参考 il2cpp TypeNameKey）
     * 格式：Namespace.TypeName`Arity（泛型参数数量）
     * 嵌套类：OuterType+NestedType
     * @param Namespace 命名空间
     * @param Name 类型名
     * @param Arity 泛型参数数量（默认 0）
     * @return 类型唯一名字符串
     */
    inline FString MakeTypeName(const FString& Namespace, const FString& Name, int32_t Arity = 0)
    {
        FString Result;
        if (!Namespace.IsEmpty())
        {
            Result = Namespace + TEXT(".") + Name;
        }
        else
        {
            Result = Name;
        }
        if (Arity > 0)
        {
            Result += TEXT("`") + FString::FromInt(Arity);
        }
        return Result;
    }

    /**
     * 生成方法唯一名（参考 il2cpp MethodNameKey）
     * 格式：DeclaringType::MethodName(ParamType1,ParamType2,...):ReturnType
     * @param DeclaringType 声明类型名
     * @param Name 方法名
     * @param ParamTypes 参数类型列表
     * @param ReturnType 返回类型名
     * @return 方法唯一名字符串
     */
    inline FString MakeMethodName(const FString& DeclaringType, const FString& Name,
                                  const TArray<FString>& ParamTypes, const FString& ReturnType)
    {
        FString Result = DeclaringType + TEXT("::") + Name + TEXT("(");
        for (int32_t i = 0; i < ParamTypes.Num(); ++i)
        {
            if (i > 0)
            {
                Result += TEXT(",");
            }
            Result += ParamTypes[i];
        }
        Result += TEXT("):") + ReturnType;
        return Result;
    }

    /**
     * 生成字段唯一名（参考 il2cpp FieldNameKey）
     * 格式：DeclaringType::FieldName:FieldType
     * @param DeclaringType 声明类型名
     * @param Name 字段名
     * @param FieldType 字段类型名
     * @return 字段唯一名字符串
     */
    inline FString MakeFieldName(const FString& DeclaringType, const FString& Name,
                                 const FString& FieldType)
    {
        return DeclaringType + TEXT("::") + Name + TEXT(":") + FieldType;
    }

    /**
     * 生成泛型实例化类型名
     * 格式：GenericType`Arity<ArgType1,ArgType2,...>
     * @param GenericType 泛型类型名
     * @param Arity 泛型参数数量
     * @param ArgTypes 泛型参数类型列表
     * @return 泛型实例化类型名字符串
     */
    inline FString MakeGenericInstName(const FString& GenericType, int32_t Arity,
                                       const TArray<FString>& ArgTypes)
    {
        FString Result = GenericType + TEXT("`") + FString::FromInt(Arity) + TEXT("<");
        for (int32_t i = 0; i < ArgTypes.Num(); ++i)
        {
            if (i > 0)
            {
                Result += TEXT(",");
            }
            Result += ArgTypes[i];
        }
        Result += TEXT(">");
        return Result;
    }

    /**
     * 生成数组类型名
     * 格式：ElementType[]
     * @param ElementType 元素类型名
     * @return 数组类型名字符串
     */
    inline FString MakeArrayTypeName(const FString& ElementType)
    {
        return ElementType + TEXT("[]");
    }

    /**
     * 生成指针类型名
     * 格式：ElementType*
     * @param ElementType 元素类型名
     * @return 指针类型名字符串
     */
    inline FString MakePointerTypeName(const FString& ElementType)
    {
        return ElementType + TEXT("*");
    }

    /**
     * 生成引用类型名
     * 格式：ElementType&
     * @param ElementType 元素类型名
     * @return 引用类型名字符串
     */
    inline FString MakeRefTypeName(const FString& ElementType)
    {
        return ElementType + TEXT("&");
    }
}

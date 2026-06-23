#pragma once

#include "CoreMinimal.h"

class FIrFieldDef;

/**
 * 字段注册表
 * 运行时字段注册表，按名称/偏移查找字段定义
 */
class FIrFieldRegistry
{
public:
    /** 构造函数 */
    FIrFieldRegistry();
    /** 析构函数 */
    ~FIrFieldRegistry();

    /** 注册字段定义 */
    bool RegisterField(FIrFieldDef* FieldDef);

    /** 注销字段定义 */
    bool UnregisterField(const FString& FieldName);

    /** 按字段名查找字段定义 */
    FIrFieldDef* FindByName(const FString& FieldName) const;

    /** 按字段 ID 查找字段定义 */
    FIrFieldDef* FindById(int32_t FieldId) const;

    /** 按声明类型查找字段列表 */
    TArray<FIrFieldDef*> FindByDeclaringType(const FString& TypeName) const;

    /** 获取所有已注册字段数量 */
    int32_t GetCount() const;

    /** 获取所有已注册字段 */
    const TArray<FIrFieldDef*>& GetAllFields() const;

    /** 清空注册表 */
    void Clear();

    /** 分配下一个字段 ID */
    int32_t AllocateFieldId();

private:
    /** 字段名到字段定义映射 */
    TMap<FString, FIrFieldDef*> NameToField;
    /** 字段ID到字段定义映射 */
    TMap<int32_t, FIrFieldDef*> IdToField;
    /** 声明类型到字段列表映射 */
    TMap<FString, TArray<FIrFieldDef*>> TypeToFields;
    /** 所有字段列表 */
    TArray<FIrFieldDef*> AllFields;
    /** 下一个可分配的字段 ID */
    int32_t NextFieldId = 0;
};

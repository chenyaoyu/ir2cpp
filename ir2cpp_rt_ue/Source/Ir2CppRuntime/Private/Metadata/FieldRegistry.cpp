#include "Metadata/FieldRegistry.h"
#include "Metadata/MetadataTypes.h"

FIrFieldRegistry::FIrFieldRegistry()
{
}

FIrFieldRegistry::~FIrFieldRegistry()
{
    Clear();
}

bool FIrFieldRegistry::RegisterField(FIrFieldDef* FieldDef)
{
    if (!FieldDef)
    {
        return false;
    }

    /* 检查是否已注册（按名称） */
    if (NameToField.Contains(FieldDef->Name))
    {
        return false;
    }

    /* 添加到名称映射 */
    NameToField.Add(FieldDef->Name, FieldDef);

    /* 添加到 ID 映射 */
    int32_t FieldId = AllocateFieldId();
    IdToField.Add(FieldId, FieldDef);

    /* 添加到声明类型映射 */
    FString DeclaringTypeName;
    if (FieldDef->DeclaringType != nullptr)
    {
        DeclaringTypeName = FieldDef->DeclaringType->Name;
    }
    TypeToFields.FindOrAdd(DeclaringTypeName).Add(FieldDef);

    /* 添加到列表 */
    AllFields.Add(FieldDef);

    return true;
}

bool FIrFieldRegistry::UnregisterField(const FString& FieldName)
{
    /* 查找字段定义 */
    FIrFieldDef** Found = NameToField.Find(FieldName);
    if (!Found)
    {
        return false;
    }

    FIrFieldDef* FieldDef = *Found;

    /* 从名称映射移除 */
    NameToField.Remove(FieldName);

    /* 从 ID 映射移除 */
    for (auto It = IdToField.CreateIterator(); It; ++It)
    {
        if (It.Value() == FieldDef)
        {
            It.RemoveCurrent();
            break;
        }
    }

    /* 从声明类型映射移除 */
    for (auto& Pair : TypeToFields)
    {
        Pair.Value.Remove(FieldDef);
    }

    /* 从列表移除 */
    AllFields.Remove(FieldDef);

    return true;
}

FIrFieldDef* FIrFieldRegistry::FindByName(const FString& FieldName) const
{
    FIrFieldDef* const* Found = NameToField.Find(FieldName);
    return Found ? *Found : nullptr;
}

FIrFieldDef* FIrFieldRegistry::FindById(int32_t FieldId) const
{
    FIrFieldDef* const* Found = IdToField.Find(FieldId);
    return Found ? *Found : nullptr;
}

TArray<FIrFieldDef*> FIrFieldRegistry::FindByDeclaringType(const FString& TypeName) const
{
    const TArray<FIrFieldDef*>* Found = TypeToFields.Find(TypeName);
    return Found ? *Found : TArray<FIrFieldDef*>();
}

int32_t FIrFieldRegistry::GetCount() const
{
    return AllFields.Num();
}

const TArray<FIrFieldDef*>& FIrFieldRegistry::GetAllFields() const
{
    return AllFields;
}

void FIrFieldRegistry::Clear()
{
    /* 释放所有字段定义的内存 */
    for (FIrFieldDef* FieldDef : AllFields)
    {
        if (FieldDef)
        {
            delete FieldDef;
        }
    }

    NameToField.Empty();
    IdToField.Empty();
    TypeToFields.Empty();
    AllFields.Empty();
    NextFieldId = 0;
}

int32_t FIrFieldRegistry::AllocateFieldId()
{
    return NextFieldId++;
}

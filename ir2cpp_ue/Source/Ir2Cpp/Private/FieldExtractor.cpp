#include "FieldExtractor.h"
#include "IrNameKey.h"
#include "IrStackType.h"

/**
 * 构造函数
 */
FIrFieldExtractor::FIrFieldExtractor()
{
}

/**
 * 析构函数
 */
FIrFieldExtractor::~FIrFieldExtractor()
{
}

/**
 * 从 AST 数据提取字段定义列表
 * 遍历 FAstData 中的所有类定义，对每个类的每个字段：
 * 1. 通过类名在 InOutTypeDefs 中查找对应的 TypeDef
 * 2. 将 FAstFieldInfo 转换为 FIrpFieldDefinition，分配全局字段索引
 * 3. 解析字段类型到类型索引（FieldTypeIndex）
 * 4. 更新 TypeDef 的 FieldIndices 指向正确的全局字段索引
 * 5. 静态字段偏移量设为 -1，实例字段偏移量从 TypeDef.FieldOffsets 获取
 * @param AstData AST 数据
 * @param InOutTypeDefs 类型定义数组（会被更新 FieldIndices 和 FieldOffsets）
 * @param InOutStringTable 字符串表（会被追加新字符串）
 * @param OutFieldDefs 输出的字段定义列表
 * @return true 表示提取成功
 */
bool FIrFieldExtractor::Extract(const FAstData& AstData,
                                TArray<FIrpTypeDefinition>& InOutTypeDefs,
                                TArray<FString>& InOutStringTable,
                                TArray<FIrpFieldDefinition>& OutFieldDefs)
{
    Errors.Reset();
    OutFieldDefs.Reset();

    /* 全局字段索引计数器 */
    int32_t GlobalFieldIndex = 0;

    /* 遍历所有类 */
    for (const FAstClassInfo& ClassInfo : AstData.Classes)
    {
        /* 在 TypeDefs 中查找对应的类型定义索引 */
        int32_t TypeDefIndex = FindTypeIndexByName(InOutTypeDefs, InOutStringTable, ClassInfo.ClassName);
        if (TypeDefIndex == INDEX_NONE)
        {
            Errors.Add(FString::Printf(TEXT("FieldExtractor: 未找到类 '%s' 对应的类型定义"), *ClassInfo.ClassName));
            continue;
        }

        FIrpTypeDefinition& TypeDef = InOutTypeDefs[TypeDefIndex];

        /* 确保 FieldIndices 数组大小与字段数一致 */
        if (TypeDef.FieldIndices.Num() < ClassInfo.Fields.Num())
        {
            TypeDef.FieldIndices.SetNum(ClassInfo.Fields.Num(), INDEX_NONE);
        }

        /* 确保 FieldOffsets 数组大小与字段数一致 */
        if (TypeDef.FieldOffsets.Num() < ClassInfo.Fields.Num())
        {
            TypeDef.FieldOffsets.SetNum(ClassInfo.Fields.Num(), 0);
        }

        /* 遍历类中的所有字段 */
        for (int32_t LocalFieldIdx = 0; LocalFieldIdx < ClassInfo.Fields.Num(); ++LocalFieldIdx)
        {
            const FAstFieldInfo& FieldInfo = ClassInfo.Fields[LocalFieldIdx];

            FIrpFieldDefinition FieldDef;
            if (!ConvertFieldToFieldDef(FieldInfo, ClassInfo.ClassName, TypeDefIndex,
                                        GlobalFieldIndex, InOutStringTable, FieldDef))
            {
                Errors.Add(FString::Printf(TEXT("FieldExtractor: 转换字段失败 '%s::%s'"),
                    *ClassInfo.ClassName, *FieldInfo.FieldName));
                continue;
            }

            /* 解析字段类型到类型索引 */
            /* 去除末尾的指针和引用符号，获取基础类型名 */
            FString CleanTypeName = FieldInfo.FieldType;
            while (CleanTypeName.EndsWith(TEXT("*")) || CleanTypeName.EndsWith(TEXT("&")))
            {
                CleanTypeName = CleanTypeName.LeftChop(1);
            }
            EIrpStackType StackType = CppTypeToStackType(FieldInfo.FieldType);
            if (StackType == EIrpStackType::ValueType || StackType == EIrpStackType::Obj)
            {
                /* 值类型和对象类型可能是用户定义的类型，尝试在 TypeDefs 中查找 */
                int32_t ResolvedTypeIndex = FindTypeIndexByName(InOutTypeDefs, InOutStringTable, CleanTypeName);
                FieldDef.FieldTypeIndex = ResolvedTypeIndex;
            }
            /* 基本类型（I4/I8/R4/R8/Ptr/Ref）的 FieldTypeIndex 保持 INDEX_NONE */

            /* 设置字段偏移量：静态字段为 -1，实例字段从 TypeDef.FieldOffsets 获取 */
            if (FieldInfo.bIsStatic)
            {
                FieldDef.Offset = -1;
            }
            else
            {
                /* 从 TypeDef 的 FieldOffsets 数组中获取偏移量（由 TypeExtractor 预先计算） */
                if (LocalFieldIdx < TypeDef.FieldOffsets.Num())
                {
                    FieldDef.Offset = TypeDef.FieldOffsets[LocalFieldIdx];
                }
                else
                {
                    FieldDef.Offset = -1;
                }
            }

            /* 更新 TypeDef 的 FieldIndices，指向全局字段索引 */
            TypeDef.FieldIndices[LocalFieldIdx] = GlobalFieldIndex;

            OutFieldDefs.Add(FieldDef);
            ++GlobalFieldIndex;
        }
    }

    return Errors.Num() == 0;
}

/**
 * 获取提取错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrFieldExtractor::GetErrors() const
{
    return Errors;
}

/**
 * 将 AST 字段信息转换为 IR 字段定义
 * 映射关系：
 * - FieldName → NameStringRef（通过全局字符串表分配）
 * - ClassName → DeclaringTypeIndex（通过类型定义索引）
 * - FieldType → FieldTypeIndex（在 Extract 方法中解析，此处初始化为 INDEX_NONE）
 * - bIsStatic → bIsStatic
 * - bHasUProperty → Flags
 * - bIsLiteral → false（默认值）
 * @param FieldInfo 字段的 AST 信息
 * @param ClassName 所属类名
 * @param TypeDefIndex 所属类型定义索引
 * @param FieldIndex 字段索引
 * @param InOutStringTable 字符串表（会被追加新字符串）
 * @param OutFieldDef 输出的字段定义
 * @return true 表示转换成功
 */
bool FIrFieldExtractor::ConvertFieldToFieldDef(const FAstFieldInfo& FieldInfo,
                                               const FString& ClassName,
                                               int32_t TypeDefIndex,
                                               int32_t FieldIndex,
                                               TArray<FString>& InOutStringTable,
                                               FIrpFieldDefinition& OutFieldDef)
{
    /* 初始化字段定义 */
    FMemory::Memzero(&OutFieldDef, sizeof(FIrpFieldDefinition));
    OutFieldDef.FieldIndex = FieldIndex;
    OutFieldDef.NameStringRef = INDEX_NONE;
    OutFieldDef.DeclaringTypeIndex = TypeDefIndex;
    OutFieldDef.FieldTypeIndex = INDEX_NONE;
    OutFieldDef.Offset = -1;
    OutFieldDef.Flags = 0;
    OutFieldDef.bIsStatic = false;
    OutFieldDef.bIsLiteral = false;

    /* 设置字段名字符串引用 */
    OutFieldDef.NameStringRef = FindOrAddString(InOutStringTable, FieldInfo.FieldName);

    /* 设置声明类型索引 */
    OutFieldDef.DeclaringTypeIndex = TypeDefIndex;

    /* FieldTypeIndex 在 Extract 方法中统一解析，此处保持 INDEX_NONE */

    /* 设置静态标志 */
    OutFieldDef.bIsStatic = FieldInfo.bIsStatic;

    /* 设置常量标志（默认 false） */
    OutFieldDef.bIsLiteral = false;

    /* 设置字段标志（UPROPERTY 标记等） */
    if (FieldInfo.bHasUProperty)
    {
        OutFieldDef.Flags |= 0x00000001;
    }
    if (FieldInfo.bIsStatic)
    {
        OutFieldDef.Flags |= 0x00000010;
    }

    /* 设置访问级别标志 */
    if (FieldInfo.AccessLevel == TEXT("public"))
    {
        OutFieldDef.Flags |= 0x00000100;
    }
    else if (FieldInfo.AccessLevel == TEXT("protected"))
    {
        OutFieldDef.Flags |= 0x00000200;
    }
    else if (FieldInfo.AccessLevel == TEXT("private"))
    {
        OutFieldDef.Flags |= 0x00000400;
    }

    return true;
}

/**
 * 在字符串表中查找或添加字符串，返回索引
 * 如果字符串已存在则返回其索引，否则追加到末尾并返回新索引
 * @param InOutStringTable 字符串表（会被追加新字符串）
 * @param Str 要查找或添加的字符串
 * @return 字符串在表中的索引
 */
int32_t FIrFieldExtractor::FindOrAddString(TArray<FString>& InOutStringTable, const FString& Str)
{
    /* 在已有字符串中查找 */
    for (int32_t i = 0; i < InOutStringTable.Num(); ++i)
    {
        if (InOutStringTable[i] == Str)
        {
            return i;
        }
    }

    /* 未找到，追加新字符串 */
    int32_t NewIndex = InOutStringTable.Num();
    InOutStringTable.Add(Str);
    return NewIndex;
}

/**
 * 根据类型名在 TypeDefs 中查找类型索引
 * 通过字符串表中的类型名与目标类型名比较来查找
 * @param TypeDefs 类型定义数组
 * @param StringTable 字符串表
 * @param TypeName 类型名
 * @return 类型索引，未找到返回 INDEX_NONE
 */
int32_t FIrFieldExtractor::FindTypeIndexByName(const TArray<FIrpTypeDefinition>& TypeDefs,
                                                const TArray<FString>& StringTable,
                                                const FString& TypeName)
{
    /* 遍历所有类型定义，通过 NameStringRef 在字符串表中查找匹配的类型名 */
    for (int32_t i = 0; i < TypeDefs.Num(); ++i)
    {
        int32_t NameRef = TypeDefs[i].NameStringRef;
        if (NameRef >= 0 && NameRef < StringTable.Num())
        {
            if (StringTable[NameRef] == TypeName)
            {
                return i;
            }
        }
    }

    /* 未找到匹配的类型 */
    return INDEX_NONE;
}

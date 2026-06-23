#include "TypeExtractor.h"
#include "AstVisitor.h"
#include "IrNameKey.h"
#include "IrStackType.h"

/**
 * 构造函数 
 */
FIrTypeExtractor::FIrTypeExtractor()
{
}

/**
 * 析构函数 
 */
FIrTypeExtractor::~FIrTypeExtractor()
{
}

/**
 * 从 AST 数据提取类型定义列表
 * 遍历 FAstData 中的所有类定义，将每个 FAstClassInfo 转换为 FIrpTypeDefinition，
 * 并计算字段布局（偏移量和对齐）
 * @param AstData 输入的 AST 数据
 * @param OutTypeDefs 输出的类型定义列表
 * @return true 表示提取成功
 */
bool FIrTypeExtractor::Extract(const FAstData& AstData, TArray<FIrpTypeDefinition>& OutTypeDefs)
{
    Errors.Reset();
    OutTypeDefs.Reset();

    for (const FAstClassInfo& ClassInfo : AstData.Classes)
    {
        FIrpTypeDefinition TypeDef;
        if (!ConvertClassToTypeDef(ClassInfo, TypeDef))
        {
            Errors.Add(FString::Printf(TEXT("Failed to convert class: %s"), *ClassInfo.ClassName));
            continue;
        }

        /* 计算字段布局 */
        CalculateFieldLayout(TypeDef, ClassInfo);

        OutTypeDefs.Add(TypeDef);
    }

    return Errors.Num() == 0;
}

/**
 * 计算类型的字段布局（偏移量和对齐）
 * 遍历类中的所有字段，根据字段类型大小和对齐要求计算偏移量，
 * 最终计算类型的实例大小和对齐要求
 * @param TypeDef 类型定义（输入输出参数，会更新字段偏移和实例大小）
 * @param ClassInfo 类的 AST 信息
 */
void FIrTypeExtractor::CalculateFieldLayout(FIrpTypeDefinition& TypeDef, const FAstClassInfo& ClassInfo)
{
    int32_t CurrentOffset = 0;
    int32_t MaxAlignment = 1;

    for (int32_t i = 0; i < ClassInfo.Fields.Num(); ++i)
    {
        const FAstFieldInfo& FieldInfo = ClassInfo.Fields[i];

        /* 获取字段类型的大小和对齐 */
        EIrpStackType StackType = CppTypeToStackType(FieldInfo.FieldType);
        int32_t FieldSize = GetStackTypeSize(StackType);
        int32_t FieldAlignment = (FieldSize > 0) ? FieldSize : sizeof(void*);

        /* 值类型需要特殊处理 */
        if (StackType == EIrpStackType::ValueType)
        {
            /* 常见 UE 值类型的大小和对齐 */
            if (FieldInfo.FieldType == TEXT("FVector") || FieldInfo.FieldType == TEXT("FVector2D"))
            {
                FieldSize = FieldInfo.FieldType == TEXT("FVector") ? 24 : 16;
                FieldAlignment = 8;
            }
            else if (FieldInfo.FieldType == TEXT("FTransform"))
            {
                FieldSize = 48;
                FieldAlignment = 16;
            }
            else if (FieldInfo.FieldType == TEXT("FQuat"))
            {
                FieldSize = 16;
                FieldAlignment = 16;
            }
            else if (FieldInfo.FieldType == TEXT("FRotator"))
            {
                FieldSize = 24;
                FieldAlignment = 4;
            }
            else if (FieldInfo.FieldType == TEXT("FLinearColor"))
            {
                FieldSize = 16;
                FieldAlignment = 4;
            }
            else if (FieldInfo.FieldType == TEXT("FColor"))
            {
                FieldSize = 4;
                FieldAlignment = 4;
            }
            else if (FieldInfo.FieldType == TEXT("FIntPoint") || FieldInfo.FieldType == TEXT("FIntVector"))
            {
                FieldSize = FieldInfo.FieldType == TEXT("FIntPoint") ? 8 : 12;
                FieldAlignment = 4;
            }
            else if (FieldInfo.FieldType == TEXT("FPlane"))
            {
                FieldSize = 16;
                FieldAlignment = 4;
            }
            else
            {
                /* 未知值类型，默认使用指针大小 */
                FieldSize = sizeof(void*);
                FieldAlignment = sizeof(void*);
            }
        }

        /* 对齐当前偏移量 */
        if (FieldAlignment > 0)
        {
            CurrentOffset = (CurrentOffset + FieldAlignment - 1) & ~(FieldAlignment - 1);
        }

        /* 更新字段偏移量 */
        /* 确保偏移量数组大小与字段数一致 */
        if (TypeDef.FieldOffsets.Num() < TypeDef.FieldIndices.Num())
        {
            TypeDef.FieldOffsets.SetNum(TypeDef.FieldIndices.Num());
        }

        /* 写回字段偏移量 */
        if (i < TypeDef.FieldOffsets.Num())
        {
            TypeDef.FieldOffsets[i] = CurrentOffset;
        }

        /* 更新最大对齐 */
        if (FieldAlignment > MaxAlignment)
        {
            MaxAlignment = FieldAlignment;
        }

        CurrentOffset += FieldSize;
    }

    /* 对齐实例大小 */
    if (MaxAlignment > 1)
    {
        CurrentOffset = (CurrentOffset + MaxAlignment - 1) & ~(MaxAlignment - 1);
    }

    /* 设置实例大小和对齐 */
    TypeDef.InstanceSize = CurrentOffset;
    TypeDef.Alignment = MaxAlignment;
}

/**
 * 获取提取错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrTypeExtractor::GetErrors() const
{
    return Errors;
}

/**
 * 将 AST 类信息转换为 IR 类型定义
 * 映射关系：
 * - ClassName → NameStringRef（通过全局字符串表分配）
 * - Namespace → NamespaceStringRef
 * - ParentClassName → ParentTypeIndex（通过类型名查找）
 * - bIsStruct → bIsValueType
 * - bIsAbstract → bIsAbstract
 * - Fields → FieldIndices
 * - Methods → MethodIndices
 * - TemplateParams → GenericArgIndices
 * @param ClassInfo 类的 AST 信息
 * @param OutTypeDef 输出的类型定义
 * @return true 表示转换成功
 */
bool FIrTypeExtractor::ConvertClassToTypeDef(const FAstClassInfo& ClassInfo, FIrpTypeDefinition& OutTypeDef)
{
    /* 初始化类型定义 */
    FMemory::Memzero(&OutTypeDef, sizeof(FIrpTypeDefinition));
    OutTypeDef.TypeIndex = INDEX_NONE;
    OutTypeDef.ParentTypeIndex = INDEX_NONE;
    OutTypeDef.OuterTypeIndex = INDEX_NONE;
    OutTypeDef.DeclaringMethodIndex = INDEX_NONE;
    OutTypeDef.VirtualMethodCount = 0;
    OutTypeDef.InstanceSize = 0;
    OutTypeDef.Alignment = 0;
    OutTypeDef.Flags = 0;

    /* 设置类型名和命名空间（字符串引用索引，后续由字符串表分配） */
    OutTypeDef.NameStringRef = 0;
    OutTypeDef.NamespaceStringRef = 0;

    /* 设置类型属性 */
    OutTypeDef.bIsValueType = ClassInfo.bIsStruct;
    OutTypeDef.bIsAbstract = ClassInfo.bIsAbstract;
    OutTypeDef.bIsInterface = false;
    OutTypeDef.bIsSealed = false;
    OutTypeDef.bIsEnum = false;
    OutTypeDef.bIsDelegate = false;

    /* 设置 UCLASS 标记 */
    if (ClassInfo.bHasUClass)
    {
        OutTypeDef.Flags |= 0x00000001;
    }

    /* 设置字段索引列表（索引值后续由全局字段表分配） */
    OutTypeDef.FieldIndices.Reset();
    for (int32_t i = 0; i < ClassInfo.Fields.Num(); ++i)
    {
        OutTypeDef.FieldIndices.Add(INDEX_NONE);
    }

    /* 设置方法索引列表，并统计虚方法数量 */
    OutTypeDef.MethodIndices.Reset();
    int32_t VirtualCount = 0;
    for (int32_t i = 0; i < ClassInfo.Methods.Num(); ++i)
    {
        OutTypeDef.MethodIndices.Add(INDEX_NONE);
        if (ClassInfo.Methods[i].bIsVirtual)
        {
            ++VirtualCount;
        }
    }
    OutTypeDef.VirtualMethodCount = VirtualCount;

    /* 设置接口索引列表 */
    OutTypeDef.InterfaceIndices.Reset();

    /* 设置泛型参数索引列表 */
    OutTypeDef.GenericArgIndices.Reset();
    for (int32_t i = 0; i < ClassInfo.TemplateParams.Num(); ++i)
    {
        OutTypeDef.GenericArgIndices.Add(INDEX_NONE);
    }

    return true;
}

/**
 * 计算字段偏移量
 * 根据字段类型和当前偏移量，计算对齐后的字段偏移
 * @param TypeDef 所属类型定义
 * @param FieldType 字段类型名
 * @param CurrentOffset 当前偏移量
 * @return 对齐后的字段偏移量
 */
int32_t FIrTypeExtractor::CalculateFieldOffset(const FIrpTypeDefinition& TypeDef, const FString& FieldType, int32_t CurrentOffset)
{
    EIrpStackType StackType = CppTypeToStackType(FieldType);
    int32_t FieldSize = GetStackTypeSize(StackType);
    int32_t FieldAlignment = (FieldSize > 0) ? FieldSize : sizeof(void*);

    /* 值类型特殊处理 */
    if (StackType == EIrpStackType::ValueType)
    {
        if (FieldType == TEXT("FVector"))
        {
            FieldSize = 24;
            FieldAlignment = 8;
        }
        else if (FieldType == TEXT("FTransform"))
        {
            FieldSize = 48;
            FieldAlignment = 16;
        }
        else if (FieldType == TEXT("FQuat"))
        {
            FieldSize = 16;
            FieldAlignment = 16;
        }
        else if (FieldType == TEXT("FRotator"))
        {
            FieldSize = 24;
            FieldAlignment = 4;
        }
        else
        {
            FieldSize = sizeof(void*);
            FieldAlignment = sizeof(void*);
        }
    }

    /* 对齐偏移量 */
    if (FieldAlignment > 0)
    {
        CurrentOffset = (CurrentOffset + FieldAlignment - 1) & ~(FieldAlignment - 1);
    }

    return CurrentOffset;
}

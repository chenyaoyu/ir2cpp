#include "ir2cpp_runtime/MetadataLoader.h"

namespace ir2cpp_runtime
{

    bool FIrMetadataLoader::LoadFromDll(const TArray<uint8_t>& DllData)
    {
        // 反序列化DLL数据
        if (!FIrDeserializer::Deserialize(DllData, DllData_))
        {
            return false;
        }

        // 注册所有类型到类型注册表
        for (int32_t i = 0; i < static_cast<int32_t>(DllData_.TypeDefs.size()); ++i)
        {
            const FIrpSerializedTypeDef& SerTypeDef = DllData_.TypeDefs[i];

            FIrRuntimeTypeInfo TypeInfo;
            TypeInfo.TypeDefIndex = i;
            TypeInfo.ParentTypeIndex = SerTypeDef.ParentTypeIndex;
            TypeInfo.OuterTypeIndex = SerTypeDef.OuterTypeIndex;
            TypeInfo.InstanceSize = SerTypeDef.InstanceSize;
            TypeInfo.Alignment = SerTypeDef.Alignment;
            TypeInfo.VirtualMethodCount = SerTypeDef.VirtualMethodCount;
            TypeInfo.VTablePtr = nullptr;
            TypeInfo.StaticFieldsPtr = nullptr;

            // 设置类型标志
            TypeInfo.Flags.bIsValueType = SerTypeDef.bIsValueType;
            TypeInfo.Flags.bIsAbstract = SerTypeDef.bIsAbstract;
            TypeInfo.Flags.bIsInterface = SerTypeDef.bIsInterface;
            TypeInfo.Flags.bIsSealed = SerTypeDef.bIsSealed;
            TypeInfo.Flags.bIsEnum = SerTypeDef.bIsEnum;
            TypeInfo.Flags.bIsDelegate = SerTypeDef.bIsDelegate;
            TypeInfo.Flags.bIsDheHotUpdate = SerTypeDef.bIsDheHotUpdate;
            TypeInfo.Flags.bIsArray = 0;
            // 版本 3 新增：填充 HFA 信息（用于 ARM64 struct 参数 ABI 分类）
            TypeInfo.Flags.bIsHfa = SerTypeDef.bIsHfa;
            TypeInfo.Flags.HfaElementType = SerTypeDef.HfaElementType;
            TypeInfo.Flags.HfaElementCount = SerTypeDef.HfaElementCount;

            // 从字符串表获取类型名和命名空间
            if (SerTypeDef.NameStringRef >= 0 &&
                SerTypeDef.NameStringRef < static_cast<int32_t>(DllData_.StringTable.size()))
            {
                TypeInfo.Name = DllData_.StringTable[SerTypeDef.NameStringRef];
            }
            if (SerTypeDef.NamespaceStringRef >= 0 &&
                SerTypeDef.NamespaceStringRef < static_cast<int32_t>(DllData_.StringTable.size()))
            {
                TypeInfo.Namespace = DllData_.StringTable[SerTypeDef.NamespaceStringRef];
            }

            // 填充字段索引列表
            TypeInfo.FieldIndices.resize(SerTypeDef.FieldCount);
            for (int32_t f = 0; f < SerTypeDef.FieldCount; ++f)
            {
                int32_t Idx = SerTypeDef.FieldStartIndex + f;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.TypeFieldIndices.size()))
                {
                    TypeInfo.FieldIndices[f] = DllData_.TypeFieldIndices[Idx];
                }
            }

            // 版本 3 新增：填充字段类型索引列表（用于 HFA 识别和 struct 参数 ABI 分类）
            TypeInfo.FieldTypeIndices.resize(SerTypeDef.FieldCount);
            for (int32_t f = 0; f < SerTypeDef.FieldCount; ++f)
            {
                int32_t Idx = SerTypeDef.FieldTypeStartIndex + f;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.TypeFieldTypeIndices.size()))
                {
                    TypeInfo.FieldTypeIndices[f] = DllData_.TypeFieldTypeIndices[Idx];
                }
                else
                {
                    TypeInfo.FieldTypeIndices[f] = -1;
                }
            }

            // 版本 3 新增：填充字段偏移列表（用于 struct 参数提取）
            TypeInfo.FieldOffsets.resize(SerTypeDef.FieldCount);
            for (int32_t f = 0; f < SerTypeDef.FieldCount; ++f)
            {
                int32_t Idx = SerTypeDef.FieldOffsetStartIndex + f;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.TypeFieldOffsets.size()))
                {
                    TypeInfo.FieldOffsets[f] = DllData_.TypeFieldOffsets[Idx];
                }
                else
                {
                    TypeInfo.FieldOffsets[f] = 0;
                }
            }

            // 填充方法索引列表
            TypeInfo.MethodIndices.resize(SerTypeDef.MethodCount);
            for (int32_t m = 0; m < SerTypeDef.MethodCount; ++m)
            {
                int32_t Idx = SerTypeDef.MethodStartIndex + m;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.TypeMethodIndices.size()))
                {
                    TypeInfo.MethodIndices[m] = DllData_.TypeMethodIndices[Idx];
                }
            }

            // 填充接口索引列表
            TypeInfo.InterfaceIndices.resize(SerTypeDef.InterfaceCount);
            for (int32_t ifc = 0; ifc < SerTypeDef.InterfaceCount; ++ifc)
            {
                int32_t Idx = SerTypeDef.InterfaceStartIndex + ifc;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.TypeInterfaceIndices.size()))
                {
                    TypeInfo.InterfaceIndices[ifc] = DllData_.TypeInterfaceIndices[Idx];
                }
            }

            // 填充泛型参数索引列表
            TypeInfo.GenericArgIndices.resize(SerTypeDef.GenericArgCount);
            for (int32_t g = 0; g < SerTypeDef.GenericArgCount; ++g)
            {
                int32_t Idx = SerTypeDef.GenericArgStartIndex + g;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.TypeGenericArgIndices.size()))
                {
                    TypeInfo.GenericArgIndices[g] = DllData_.TypeGenericArgIndices[Idx];
                }
            }

            TypeRegistry_.RegisterType(TypeInfo);
        }

        // 注册所有方法到方法注册表
        for (int32_t i = 0; i < static_cast<int32_t>(DllData_.MethodDefs.size()); ++i)
        {
            const FIrpSerializedMethodDef& SerMethodDef = DllData_.MethodDefs[i];

            FIrRuntimeMethodInfo MethodInfo;
            MethodInfo.MethodDefIndex = i;
            MethodInfo.DeclaringTypeIndex = SerMethodDef.DeclaringTypeIndex;
            MethodInfo.ReturnTypeIndex = SerMethodDef.ReturnTypeIndex;
            MethodInfo.ParamCount = SerMethodDef.ParamCount;
            MethodInfo.IrCodeOffset = SerMethodDef.IrCodeOffset;
            MethodInfo.IrCodeSize = SerMethodDef.IrCodeSize;
            MethodInfo.LocalCount = SerMethodDef.LocalCount;
            MethodInfo.RegCount = SerMethodDef.RegCount;
            MethodInfo.Slot = SerMethodDef.Slot;
            MethodInfo.ExHandlerStartIndex = SerMethodDef.ExHandlerStartIndex;
            MethodInfo.ExHandlerCount = SerMethodDef.ExHandlerCount;
            // 版本 3 新增：填充返回类型大小（用于 struct 返回值缓冲区分配）
            MethodInfo.ReturnTypeSize = SerMethodDef.ReturnTypeSize;

            // 设置方法标志
            MethodInfo.Flags.bIsStatic = (SerMethodDef.Flags & 0x0010) ? 1 : 0;
            MethodInfo.Flags.bIsVirtual = (SerMethodDef.Flags & 0x0040) ? 1 : 0;
            MethodInfo.Flags.bIsAbstract = (SerMethodDef.Flags & 0x0400) ? 1 : 0;
            MethodInfo.Flags.bIsCtor = (SerMethodDef.Flags & 0x1800) ? 1 : 0;
            MethodInfo.Flags.bIsDheReplaced = SerMethodDef.bIsDheReplaced;
            MethodInfo.Flags.bIsDheAdded = SerMethodDef.bIsDheAdded;
            MethodInfo.Flags.bIsInterpreted = (SerMethodDef.IrCodeOffset >= 0) ? 1 : 0;
            MethodInfo.Flags.bIsVarArg = SerMethodDef.bIsVarArg;

            // 从字符串表获取方法名
            if (SerMethodDef.NameStringRef >= 0 &&
                SerMethodDef.NameStringRef < static_cast<int32_t>(DllData_.StringTable.size()))
            {
                MethodInfo.Name = DllData_.StringTable[SerMethodDef.NameStringRef];
            }

            // 填充参数类型索引列表
            MethodInfo.ParameterTypeIndices.resize(SerMethodDef.ParamCount);
            for (int32_t p = 0; p < SerMethodDef.ParamCount; ++p)
            {
                int32_t Idx = SerMethodDef.ParamTypeStartIndex + p;
                if (Idx >= 0 && Idx < static_cast<int32_t>(DllData_.MethodParameterTypeIndices.size()))
                {
                    MethodInfo.ParameterTypeIndices[p] = DllData_.MethodParameterTypeIndices[Idx];
                }
            }

            MethodRegistry_.RegisterMethod(MethodInfo);
        }

        // 注册所有字段到字段注册表
        for (int32_t i = 0; i < static_cast<int32_t>(DllData_.FieldDefs.size()); ++i)
        {
            const FIrpSerializedFieldDef& SerFieldDef = DllData_.FieldDefs[i];

            FIrRuntimeFieldInfo FieldInfo;
            FieldInfo.FieldDefIndex = i;
            FieldInfo.DeclaringTypeIndex = SerFieldDef.DeclaringTypeIndex;
            FieldInfo.FieldTypeIndex = SerFieldDef.FieldTypeIndex;
            FieldInfo.Offset = SerFieldDef.Offset;
            FieldInfo.Flags = SerFieldDef.Flags;

            // 从字符串表获取字段名
            if (SerFieldDef.NameStringRef >= 0 &&
                SerFieldDef.NameStringRef < static_cast<int32_t>(DllData_.StringTable.size()))
            {
                FieldInfo.Name = DllData_.StringTable[SerFieldDef.NameStringRef];
            }

            FieldRegistry_.RegisterField(FieldInfo);
        }

        return true;
    }

    const FIrpSerializedTypeDef* FIrMetadataLoader::GetTypeDef(int32_t Index) const
    {
        if (Index < 0 || Index >= static_cast<int32_t>(DllData_.TypeDefs.size()))
        {
            return nullptr;
        }
        return &DllData_.TypeDefs[Index];
    }

    const FIrpSerializedMethodDef* FIrMetadataLoader::GetMethodDef(int32_t Index) const
    {
        if (Index < 0 || Index >= static_cast<int32_t>(DllData_.MethodDefs.size()))
        {
            return nullptr;
        }
        return &DllData_.MethodDefs[Index];
    }

    const FIrpSerializedFieldDef* FIrMetadataLoader::GetFieldDef(int32_t Index) const
    {
        if (Index < 0 || Index >= static_cast<int32_t>(DllData_.FieldDefs.size()))
        {
            return nullptr;
        }
        return &DllData_.FieldDefs[Index];
    }

    const FString* FIrMetadataLoader::GetString(int32_t Index) const
    {
        if (Index < 0 || Index >= static_cast<int32_t>(DllData_.StringTable.size()))
        {
            return nullptr;
        }
        return &DllData_.StringTable[Index];
    }

} // namespace ir2cpp_runtime

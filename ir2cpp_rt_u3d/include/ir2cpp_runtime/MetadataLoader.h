#pragma once

#include "IrPlatform.h"
#include "DllFormat.h"
#include "IrDeserializer.h"
#include "TypeRegistry.h"
#include "MethodRegistry.h"
#include "FieldRegistry.h"

namespace ir2cpp_runtime
{

    /**
     * 元数据加载器
     * 负责从DLL二进制数据加载并注册所有元数据信息到运行时注册表
     * 整合反序列化器与各注册表，提供统一的元数据访问接口
     */
    class FIrMetadataLoader
    {
    public:
        /**
         * 从DLL数据加载并注册所有元数据
         * @param DllData DLL文件的原始字节数据
         * @return true表示加载成功，false表示失败
         */
        bool LoadFromDll(const TArray<uint8_t>& DllData);

        /**
         * 获取类型定义
         * @param Index 类型定义索引
         * @return 类型定义指针，索引无效时返回nullptr
         */
        const FIrpSerializedTypeDef* GetTypeDef(int32_t Index) const;

        /**
         * 获取方法定义
         * @param Index 方法定义索引
         * @return 方法定义指针，索引无效时返回nullptr
         */
        const FIrpSerializedMethodDef* GetMethodDef(int32_t Index) const;

        /**
         * 获取字段定义
         * @param Index 字段定义索引
         * @return 字段定义指针，索引无效时返回nullptr
         */
        const FIrpSerializedFieldDef* GetFieldDef(int32_t Index) const;

        /**
         * 获取字符串
         * @param Index 字符串表索引
         * @return 字符串指针，索引无效时返回nullptr
         */
        const FString* GetString(int32_t Index) const;

        /**
         * 获取类型注册表
         * @return 类型注册表的引用
         */
        FIrTypeRegistry& GetTypeRegistry() { return TypeRegistry_; }

        /**
         * 获取类型注册表（const版本）
         * @return 类型注册表的const引用
         */
        const FIrTypeRegistry& GetTypeRegistry() const { return TypeRegistry_; }

        /**
         * 获取方法注册表
         * @return 方法注册表的引用
         */
        FIrMethodRegistry& GetMethodRegistry() { return MethodRegistry_; }

        /**
         * 获取方法注册表（const版本）
         * @return 方法注册表的const引用
         */
        const FIrMethodRegistry& GetMethodRegistry() const { return MethodRegistry_; }

        /**
         * 获取字段注册表
         * @return 字段注册表的引用
         */
        FIrFieldRegistry& GetFieldRegistry() { return FieldRegistry_; }

        /**
         * 获取字段注册表（const版本）
         * @return 字段注册表的const引用
         */
        const FIrFieldRegistry& GetFieldRegistry() const { return FieldRegistry_; }

        /**
         * 获取反序列化后的DLL数据
         * @return DLL数据的引用
         */
        FIrRuntimeDllData& GetDllData() { return DllData_; }

        /**
         * 获取反序列化后的DLL数据（const版本）
         * @return DLL数据的const引用
         */
        const FIrRuntimeDllData& GetDllData() const { return DllData_; }

    private:
        FIrRuntimeDllData DllData_;        /**< 反序列化后的DLL数据 */
        FIrTypeRegistry TypeRegistry_;     /**< 类型注册表 */
        FIrMethodRegistry MethodRegistry_; /**< 方法注册表 */
        FIrFieldRegistry FieldRegistry_;   /**< 字段注册表 */
    };

} // namespace ir2cpp_runtime

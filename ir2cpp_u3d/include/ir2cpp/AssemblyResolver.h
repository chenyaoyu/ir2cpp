#pragma once

#include "IrPlatform.h"
#include "PeMetadataParser.h"

namespace ir2cpp
{

    /**
     * 程序集信息结构体
     * 描述一个已加载的 .NET 程序集
     */
    struct FAssemblyInfo
    {
        FString Name;                    // 程序集名称（如 "mscorlib"）
        FString FullName;                // 完整名称（含版本、公钥等）
        int16_t MajorVersion;            // 主版本号
        int16_t MinorVersion;            // 次版本号
        int16_t BuildNumber;             // 构建号
        int16_t RevisionNumber;          // 修订号
        TArray<uint8_t> PublicKeyToken;  // 公钥令牌
        TSharedPtr<FPeMetadataParser> Parser; // 元数据解析器（可能为空）

        /** 默认构造函数 */
        FAssemblyInfo()
            : MajorVersion(0)
            , MinorVersion(0)
            , BuildNumber(0)
            , RevisionNumber(0)
        {
        }
    };

    /**
     * 已解析的类型信息
     * 描述一个跨程序集解析后的类型
     */
    struct FResolvedTypeInfo
    {
        FString TypeName;                // 类型名称
        FString Namespace;               // 命名空间
        FString AssemblyName;            // 所属程序集名称
        int32_t TypeDefIndex;            // 在所属程序集中的 TypeDef 索引（-1 表示未找到）
        bool bIsValueType;               // 是否值类型
        bool bIsEnum;                    // 是否枚举
        bool bIsDelegate;                // 是否委托
        bool bIsInterface;               // 是否接口
        int32_t BaseTypeDefIndex;        // 基类 TypeDef 索引（-1 表示无基类或基类在其他程序集）
        FString BaseTypeName;            // 基类名称
        FString BaseNamespace;           // 基类命名空间
        FString BaseAssemblyName;        // 基类所属程序集名称

        /** 默认构造函数 */
        FResolvedTypeInfo()
            : TypeDefIndex(-1)
            , bIsValueType(false)
            , bIsEnum(false)
            , bIsDelegate(false)
            , bIsInterface(false)
            , BaseTypeDefIndex(-1)
        {
        }
    };

    /**
     * 程序集解析器
     * 负责跨程序集类型引用解析
     * 支持 mscorlib/System.Runtime 和 UnityEngine 核心类型
     */
    class FAssemblyResolver
    {
    public:
        /** 构造函数 */
        FAssemblyResolver();

        /** 析构函数 */
        ~FAssemblyResolver();

        /**
         * 添加程序集搜索路径
         * @param SearchDir 搜索目录路径
         */
        void AddSearchPath(const FString& SearchDir);

        /**
         * 注册一个已解析的程序集
         * @param AssemblyName 程序集名称
         * @param Parser 该程序集的元数据解析器
         */
        void RegisterAssembly(const FString& AssemblyName, FPeMetadataParser* Parser);

        /**
         * 注册一个程序集文件路径
         * @param AssemblyName 程序集名称
         * @param FilePath DLL 文件路径
         * @return true 表示注册成功
         */
        bool RegisterAssemblyFile(const FString& AssemblyName, const FString& FilePath);

        /**
         * 解析 TypeRef 到具体的类型信息
         * @param TypeRefIndex TypeRef 行索引
         * @param SourceParser 源程序集的元数据解析器
         * @param OutTypeInfo 输出已解析的类型信息
         * @return true 表示解析成功
         */
        bool ResolveTypeRef(int32_t TypeRefIndex, FPeMetadataParser& SourceParser, FResolvedTypeInfo& OutTypeInfo);

        /**
         * 通过名称解析类型
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @param AssemblyName 程序集名称（空表示在所有程序集中搜索）
         * @param OutTypeInfo 输出已解析的类型信息
         * @return true 表示解析成功
         */
        bool ResolveTypeByName(const FString& TypeName, const FString& Namespace,
            const FString& AssemblyName, FResolvedTypeInfo& OutTypeInfo);

        /**
         * 检查类型是否为 mscorlib 核心类型
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @return true 表示为核心类型
         */
        bool IsCoreType(const FString& TypeName, const FString& Namespace) const;

        /**
         * 获取核心类型的 IR 类型索引
         * 用于编译器内建类型映射
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @return IR 类型索引（-1 表示非核心类型）
         */
        int32_t GetCoreTypeIndex(const FString& TypeName, const FString& Namespace) const;

        /**
         * 初始化核心类型映射表
         * 注册 mscorlib/System.Runtime 中的基本类型
         */
        void InitializeCoreTypes();

        /**
         * 获取已注册的程序集数量
         */
        int32_t GetRegisteredAssemblyCount() const;

        /**
         * 获取程序集信息
         * @param AssemblyName 程序集名称
         * @return 程序集信息指针（nullptr 表示未找到）
         */
        const FAssemblyInfo* GetAssemblyInfo(const FString& AssemblyName) const;

    private:
        /**
         * 在搜索路径中查找程序集文件
         * @param AssemblyName 程序集名称
         * @param OutFilePath 输出文件路径
         * @return true 表示找到
         */
        bool FindAssemblyFile(const FString& AssemblyName, FString& OutFilePath);

        /**
         * 加载程序集（懒加载）
         * @param AssemblyName 程序集名称
         * @return 程序集信息指针
         */
        FAssemblyInfo* LoadAssembly(const FString& AssemblyName);

        /**
         * 解析 ResolutionScope 编码索引
         * @param ResolutionScopeIndex ResolutionScope 编码索引值
         * @param SourceParser 源程序集解析器
         * @param OutAssemblyName 输出程序集名称
         */
        void ParseResolutionScope(int32_t ResolutionScopeIndex, FPeMetadataParser& SourceParser,
            FString& OutAssemblyName);

        /**
         * 在指定程序集中搜索类型定义
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @param Assembly 程序集信息
         * @param OutTypeDefIndex 输出 TypeDef 索引
         * @return true 表示找到
         */
        bool FindTypeDefInAssembly(const FString& TypeName, const FString& Namespace,
            FAssemblyInfo& Assembly, int32_t& OutTypeDefIndex);

        /**
         * 从 TypeDef 构建 FResolvedTypeInfo
         * @param TypeDefIndex TypeDef 行索引
         * @param Assembly 程序集信息
         * @param OutTypeInfo 输出类型信息
         */
        void BuildResolvedTypeInfo(int32_t TypeDefIndex, FAssemblyInfo& Assembly,
            FResolvedTypeInfo& OutTypeInfo);

        /** 搜索路径列表 */
        TArray<FString> SearchPaths_;

        /** 已注册的程序集映射（名称 → 程序集信息） */
        TMap<FString, FAssemblyInfo> Assemblies_;

        /** 核心类型映射（"Namespace.TypeName" → IR类型索引） */
        TMap<FString, int32_t> CoreTypeMap_;

        /** 核心类型名称集合 */
        TSet<FString> CoreTypeNames_;
    };

} // namespace ir2cpp

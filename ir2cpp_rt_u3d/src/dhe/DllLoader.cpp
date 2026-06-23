#include "ir2cpp_runtime/DllLoader.h"
#include "ir2cpp_runtime/DllFormat.h"
#include <chrono>
#include <fstream>
#include <cstring>

namespace ir2cpp_runtime
{

    bool FIrDllLoader::LoadFromFile(const FString& Path)
    {
        // 检查文件是否存在
        if (!std::filesystem::exists(Path))
        {
            return false;
        }

        // 以二进制模式打开文件
        std::ifstream File(Path, std::ios::binary | std::ios::ate);
        if (!File.is_open())
        {
            return false;
        }

        // 获取文件大小
        std::streamsize FileSize = File.tellg();
        if (FileSize <= 0)
        {
            return false;
        }

        File.seekg(0, std::ios::beg);

        // 读取文件内容
        TArray<uint8_t> Buffer(static_cast<size_t>(FileSize));
        if (!File.read(reinterpret_cast<char*>(Buffer.data()), FileSize))
        {
            return false;
        }

        File.close();

        // 校验DLL魔数
        if (Buffer.size() < sizeof(uint32_t))
        {
            return false;
        }

        uint32_t Magic = static_cast<uint32_t>(
            static_cast<uint32_t>(Buffer[0]) |
            (static_cast<uint32_t>(Buffer[1]) << 8) |
            (static_cast<uint32_t>(Buffer[2]) << 16) |
            (static_cast<uint32_t>(Buffer[3]) << 24)
        );

        if (Magic != IR2CPP_DLL_MAGIC)
        {
            return false;
        }

        // 提取模块名
        FString ModuleName = ExtractModuleName(Path);

        std::lock_guard<std::mutex> Lock(Mutex_);

        // 检查是否已加载
        if (LoadedModules_.find(ModuleName) != LoadedModules_.end())
        {
            return false;
        }

        // 构建模块信息
        FIrLoadedModule Module;
        Module.ModuleName = ModuleName;
        Module.Data = std::move(Buffer);
        Module.DataSize = static_cast<int32_t>(Module.Data.size());

        // 记录加载时间戳
        auto Now = std::chrono::system_clock::now();
        auto Duration = Now.time_since_epoch();
        Module.LoadTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(Duration).count();

        // 注册模块
        LoadedModules_[ModuleName] = std::move(Module);

        return true;
    }

    bool FIrDllLoader::LoadFromMemory(const TArray<uint8_t>& Data)
    {
        // 校验数据有效性
        if (Data.empty())
        {
            return false;
        }

        // 校验DLL魔数
        if (Data.size() < sizeof(uint32_t))
        {
            return false;
        }

        uint32_t Magic = static_cast<uint32_t>(
            static_cast<uint32_t>(Data[0]) |
            (static_cast<uint32_t>(Data[1]) << 8) |
            (static_cast<uint32_t>(Data[2]) << 16) |
            (static_cast<uint32_t>(Data[3]) << 24)
        );

        if (Magic != IR2CPP_DLL_MAGIC)
        {
            return false;
        }

        // 从内存加载时，使用数据哈希作为模块名
        // 计算简单的FNV哈希作为模块标识
        uint64_t Hash = 14695981039346656037ULL;
        for (size_t i = 0; i < Data.size() && i < 256; ++i)
        {
            Hash ^= static_cast<uint64_t>(Data[i]);
            Hash *= 1099511628211ULL;
        }

        FString ModuleName = "MemoryModule_" + std::to_string(Hash);

        std::lock_guard<std::mutex> Lock(Mutex_);

        // 检查是否已加载
        if (LoadedModules_.find(ModuleName) != LoadedModules_.end())
        {
            return false;
        }

        // 构建模块信息
        FIrLoadedModule Module;
        Module.ModuleName = ModuleName;
        Module.Data = Data;
        Module.DataSize = static_cast<int32_t>(Data.size());

        // 记录加载时间戳
        auto Now = std::chrono::system_clock::now();
        auto Duration = Now.time_since_epoch();
        Module.LoadTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(Duration).count();

        // 注册模块
        LoadedModules_[ModuleName] = std::move(Module);

        return true;
    }

    bool FIrDllLoader::IsLoaded(const FString& ModuleName)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return LoadedModules_.find(ModuleName) != LoadedModules_.end();
    }

    FIrLoadedModule* FIrDllLoader::GetLoadedModule(const FString& ModuleName)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = LoadedModules_.find(ModuleName);
        if (It != LoadedModules_.end())
        {
            return &It->second;
        }

        return nullptr;
    }

    const FIrLoadedModule* FIrDllLoader::GetLoadedModule(const FString& ModuleName) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = LoadedModules_.find(ModuleName);
        if (It != LoadedModules_.end())
        {
            return &It->second;
        }

        return nullptr;
    }

    bool FIrDllLoader::UnloadModule(const FString& ModuleName)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = LoadedModules_.find(ModuleName);
        if (It == LoadedModules_.end())
        {
            return false;
        }

        LoadedModules_.erase(It);
        return true;
    }

    FString FIrDllLoader::ExtractModuleName(const FString& Path)
    {
        // 使用std::filesystem提取文件名（不含扩展名）
        std::filesystem::path FilePath(Path);
        return FilePath.stem().string();
    }

} // namespace ir2cpp_runtime

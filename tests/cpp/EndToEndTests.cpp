/**
 * ir2cpp 端到端测试主程序
 * 验证C# DLL → ir2cpp编译 → .ir.dll → 运行时加载 → 解释执行的完整流程
 *
 * 测试流程：
 * 1. 使用ir2cpp编译器将C# DLL编译为.ir.dll
 * 2. 使用ir2cpp运行时加载.ir.dll
 * 3. 调用指定方法并验证返回值
 */

#include "TestFramework.h"
#include "ir2cpp/IrCompiler.h"
#include "ir2cpp_runtime/IrRuntime.h"

#include <iostream>
#include <fstream>
#include <chrono>

namespace ir2cpp_tests
{
    /**
     * 端到端测试夹具
     * 管理编译器和运行时的生命周期
     */
    class FEndToEndFixture
    {
    public:
        /** 构造函数 */
        FEndToEndFixture()
            : bCompilerReady_(false)
            , bRuntimeReady_(false)
        {
        }

        /** 析构函数 */
        ~FEndToEndFixture()
        {
            if (bRuntimeReady_)
            {
                Runtime_.Shutdown();
            }
        }

        /** 初始化编译器 */
        bool InitializeCompiler(const FString& CompilerRootPath)
        {
            CompilerRootPath_ = CompilerRootPath;
            bCompilerReady_ = true;
            return true;
        }

        /** 初始化运行时 */
        bool InitializeRuntime()
        {
            ir2cpp_runtime::FIrRuntime::FRuntimeConfig Config;
            Config.bEnableGcIntegration = false;  // 测试环境禁用GC
            Config.bEnableDhe = false;            // 基础测试不启用DHE
            Config.bVerbose = false;

            if (!Runtime_.Initialize(Config))
            {
                std::cerr << "Failed to initialize runtime" << std::endl;
                return false;
            }

            bRuntimeReady_ = true;
            return true;
        }

        /**
         * 编译C# DLL为.ir.dll
         * @param InputDllPath 输入C# DLL路径
         * @param OutputIrDllPath 输出.ir.dll路径
         * @param SearchPaths 程序集搜索路径
         * @return true表示编译成功
         */
        bool CompileDll(const FString& InputDllPath, const FString& OutputIrDllPath,
            const TArray<FString>& SearchPaths = {})
        {
            if (!bCompilerReady_)
            {
                return false;
            }

            ir2cpp::FIrCompiler Compiler;
            ir2cpp::FIrCompiler::FCompileOptions Options;
            Options.InputDllPath = InputDllPath;
            Options.OutputIrDllPath = OutputIrDllPath;
            Options.SearchPaths = SearchPaths;
            Options.bEnableOptimization = true;
            Options.bDheMode = false;
            Options.bVerbose = false;

            ir2cpp::FIrCompiler::FCompileStats Stats;
            auto Start = std::chrono::high_resolution_clock::now();
            bool bResult = Compiler.Compile(Options, Stats);
            auto End = std::chrono::high_resolution_clock::now();
            double DurationMs = std::chrono::duration<double, std::milli>(End - Start).count();

            if (bResult)
            {
                std::cout << "Compile succeeded in " << DurationMs << "ms" << std::endl;
                std::cout << "  Types: " << Stats.TypeCount << std::endl;
                std::cout << "  Methods: " << Stats.MethodCount << std::endl;
                std::cout << "  Fields: " << Stats.FieldCount << std::endl;
                std::cout << "  IR Instructions: " << Stats.IrInstructionCount << std::endl;
                std::cout << "  Output size: " << Stats.OutputFileSize << " bytes" << std::endl;
            }
            else
            {
                std::cerr << "Compile failed" << std::endl;
            }

            return bResult;
        }

        /**
         * 从内存编译C# DLL
         * @param DllData DLL二进制数据
         * @param OutIrDllData 输出.ir.dll二进制数据
         * @return true表示编译成功
         */
        bool CompileFromMemory(const TArray<uint8_t>& DllData, TArray<uint8_t>& OutIrDllData)
        {
            if (!bCompilerReady_)
            {
                return false;
            }

            ir2cpp::FIrCompiler Compiler;
            ir2cpp::FIrCompiler::FCompileOptions Options;
            Options.bEnableOptimization = true;
            Options.bDheMode = false;
            Options.bVerbose = false;

            ir2cpp::FIrCompiler::FCompileStats Stats;
            return Compiler.CompileFromMemory(DllData, Options, OutIrDllData, Stats);
        }

        /**
         * 加载.ir.dll到运行时
         * @param IrDllPath .ir.dll文件路径
         * @return true表示加载成功
         */
        bool LoadIrDll(const FString& IrDllPath)
        {
            if (!bRuntimeReady_)
            {
                return false;
            }
            return Runtime_.LoadHotUpdateDll(IrDllPath);
        }

        /**
         * 从内存加载.ir.dll到运行时
         * @param IrDllData .ir.dll二进制数据
         * @return true表示加载成功
         */
        bool LoadIrDllFromMemory(const TArray<uint8_t>& IrDllData)
        {
            if (!bRuntimeReady_)
            {
                return false;
            }
            return Runtime_.LoadHotUpdateDllFromMemory(IrDllData);
        }

        /**
         * 调用静态方法并验证int32返回值
         * @param MethodIndex 方法索引
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param Expected 期望返回值
         * @param OutMessage 输出消息
         * @return true表示测试通过
         */
        bool CallStaticMethodAndVerifyInt32(int32_t MethodIndex,
            ir2cpp_runtime::FIrRuntimeValue* Args, int32_t ArgCount,
            int32_t Expected, FString& OutMessage)
        {
            ir2cpp_runtime::FIrRuntimeValue Result;
            if (!Runtime_.CallMethod(MethodIndex, Args, ArgCount, Result))
            {
                OutMessage = "CallMethod failed";
                return false;
            }

            if (Result.I4 != Expected)
            {
                OutMessage = "Expected: " + std::to_string(Expected) +
                    ", Actual: " + std::to_string(Result.I4);
                return false;
            }

            return true;
        }

        /**
         * 通过方法全限定名查找方法索引
         * @param Namespace 命名空间
         * @param TypeName 类型名
         * @param MethodName 方法名
         * @return 方法索引，未找到返回-1
         */
        int32_t FindMethodIndex(const FString& Namespace, const FString& TypeName, const FString& MethodName)
        {
            /* 构建全限定名：Namespace.TypeName::MethodName */
            FString FullName;
            if (!Namespace.empty())
            {
                FullName = Namespace + "." + TypeName + "::" + MethodName;
            }
            else
            {
                FullName = TypeName + "::" + MethodName;
            }
            return Runtime_.GetMethodRegistry().FindByName(FullName);
        }

        /** 获取运行时 */
        ir2cpp_runtime::FIrRuntime& GetRuntime() { return Runtime_; }

        /** 读取文件到字节数组 */
        static bool ReadFileToBytes(const FString& Path, TArray<uint8_t>& OutBytes)
        {
            std::ifstream File(Path, std::ios::binary | std::ios::ate);
            if (!File.is_open())
            {
                return false;
            }
            std::streamsize Size = File.tellg();
            File.seekg(0, std::ios::beg);
            OutBytes.resize(static_cast<size_t>(Size));
            if (!File.read(reinterpret_cast<char*>(OutBytes.data()), Size))
            {
                return false;
            }
            return true;
        }

    private:
        FString CompilerRootPath_;          // 编译器根路径
        ir2cpp_runtime::FIrRuntime Runtime_; // 运行时实例
        bool bCompilerReady_;               // 编译器是否就绪
        bool bRuntimeReady_;                // 运行时是否就绪
    };

    /**
     * 注册编译器端到端测试用例
     * 这些测试验证编译器能够正确解析C# DLL并生成.ir.dll
     */
    void RegisterCompilerTests(FTestSuite& Suite, FEndToEndFixture& Fixture)
    {
        // 测试1：编译简单算术DLL
        Suite.AddTest("Compile.ArithmeticDll", "Compiler", [&Fixture](FString& OutMessage) -> bool
        {
            FString InputDll = "tests/data/TestCases.dll";
            FString OutputDll = "tests/output/TestCases.ir.dll";

            if (!Fixture.CompileDll(InputDll, OutputDll))
            {
                OutMessage = "Failed to compile TestCases.dll";
                return false;
            }
            return true;
        });

        // 测试2：验证编译统计信息
        Suite.AddTest("Compile.VerifyStats", "Compiler", [&Fixture](FString& OutMessage) -> bool
        {
            FString InputDll = "tests/data/TestCases.dll";
            FString OutputDll = "tests/output/TestCases.ir.dll";

            ir2cpp::FIrCompiler Compiler;
            ir2cpp::FIrCompiler::FCompileOptions Options;
            Options.InputDllPath = InputDll;
            Options.OutputIrDllPath = OutputDll;
            Options.bEnableOptimization = true;

            ir2cpp::FIrCompiler::FCompileStats Stats;
            if (!Compiler.Compile(Options, Stats))
            {
                OutMessage = "Compile failed";
                return false;
            }

            // 验证编译生成了类型和方法
            if (Stats.TypeCount <= 0)
            {
                OutMessage = "TypeCount should be > 0, got: " + std::to_string(Stats.TypeCount);
                return false;
            }

            if (Stats.MethodCount <= 0)
            {
                OutMessage = "MethodCount should be > 0, got: " + std::to_string(Stats.MethodCount);
                return false;
            }

            return true;
        });

        // 测试3：验证输出文件存在且非空
        Suite.AddTest("Compile.OutputFileValid", "Compiler", [&Fixture](FString& OutMessage) -> bool
        {
            FString OutputDll = "tests/output/TestCases.ir.dll";

            std::ifstream File(OutputDll, std::ios::binary | std::ios::ate);
            if (!File.is_open())
            {
                OutMessage = "Output file does not exist: " + OutputDll;
                return false;
            }

            std::streamsize Size = File.tellg();
            if (Size <= 0)
            {
                OutMessage = "Output file is empty";
                return false;
            }

            OutMessage = "Output file size: " + std::to_string(Size) + " bytes";
            return true;
        });
    }

    /**
     * 注册运行时端到端测试用例
     * 这些测试验证运行时能够加载.ir.dll并正确执行方法
     */
    void RegisterRuntimeTests(FTestSuite& Suite, FEndToEndFixture& Fixture)
    {
        // 测试1：加载.ir.dll
        Suite.AddTest("Runtime.LoadIrDll", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            FString IrDllPath = "tests/output/TestCases.ir.dll";

            if (!Fixture.LoadIrDll(IrDllPath))
            {
                OutMessage = "Failed to load .ir.dll";
                return false;
            }
            return true;
        });

        // 测试2：调用Add方法
        Suite.AddTest("Runtime.CallAdd", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            /* 通过方法名动态查找方法索引，避免硬编码 */
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "Arithmetic", "Add");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.Arithmetic.Add";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[2];
            Args[0].I4 = 3;
            Args[1].I4 = 4;

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 2, 7, OutMessage);
        });

        // 测试3：调用Subtract方法
        Suite.AddTest("Runtime.CallSubtract", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "Arithmetic", "Subtract");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.Arithmetic.Subtract";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[2];
            Args[0].I4 = 10;
            Args[1].I4 = 3;

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 2, 7, OutMessage);
        });

        // 测试4：调用Multiply方法
        Suite.AddTest("Runtime.CallMultiply", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "Arithmetic", "Multiply");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.Arithmetic.Multiply";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[2];
            Args[0].I4 = 6;
            Args[1].I4 = 7;

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 2, 42, OutMessage);
        });

        // 测试5：调用Factorial方法（递归）
        Suite.AddTest("Runtime.CallFactorial", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "Arithmetic", "Factorial");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.Arithmetic.Factorial";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[1];
            Args[0].I4 = 5;

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 1, 120, OutMessage);
        });

        // 测试6：调用Fibonacci方法（递归）
        Suite.AddTest("Runtime.CallFibonacci", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "Arithmetic", "Fibonacci");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.Arithmetic.Fibonacci";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[1];
            Args[0].I4 = 10;

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 1, 55, OutMessage);
        });

        // 测试7：调用SumRange方法（循环）
        Suite.AddTest("Runtime.CallSumRange", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "ControlFlow", "SumRange");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.ControlFlow.SumRange";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[2];
            Args[0].I4 = 1;
            Args[1].I4 = 101;  // 1+2+...+100 = 5050

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 2, 5050, OutMessage);
        });

        // 测试8：调用Max方法（条件判断）
        Suite.AddTest("Runtime.CallMax", "Runtime", [&Fixture](FString& OutMessage) -> bool
        {
            int32_t MethodIndex = Fixture.FindMethodIndex("Ir2cppTests", "ControlFlow", "Max");
            if (MethodIndex < 0)
            {
                OutMessage = "Method not found: Ir2cppTests.ControlFlow.Max";
                return false;
            }

            ir2cpp_runtime::FIrRuntimeValue Args[2];
            Args[0].I4 = 15;
            Args[1].I4 = 8;

            return Fixture.CallStaticMethodAndVerifyInt32(MethodIndex, Args, 2, 15, OutMessage);
        });
    }

    /**
     * 注册内存模式端到端测试用例
     * 这些测试验证从内存编译和加载的完整流程
     */
    void RegisterMemoryModeTests(FTestSuite& Suite, FEndToEndFixture& Fixture)
    {
        // 测试1：从内存编译和加载
        Suite.AddTest("MemoryMode.CompileAndLoad", "MemoryMode", [&Fixture](FString& OutMessage) -> bool
        {
            FString InputDll = "tests/data/TestCases.dll";

            // 读取DLL到内存
            TArray<uint8_t> DllData;
            if (!FEndToEndFixture::ReadFileToBytes(InputDll, DllData))
            {
                OutMessage = "Failed to read DLL file: " + InputDll;
                return false;
            }

            // 从内存编译
            TArray<uint8_t> IrDllData;
            if (!Fixture.CompileFromMemory(DllData, IrDllData))
            {
                OutMessage = "Failed to compile from memory";
                return false;
            }

            if (IrDllData.empty())
            {
                OutMessage = "Compiled .ir.dll data is empty";
                return false;
            }

            // 从内存加载
            if (!Fixture.LoadIrDllFromMemory(IrDllData))
            {
                OutMessage = "Failed to load .ir.dll from memory";
                return false;
            }

            return true;
        });
    }

} // namespace ir2cpp_tests

/**
 * 主函数
 * 运行所有端到端测试
 */
int main(int argc, char* argv[])
{
    using namespace ir2cpp_tests;

    std::cout << "ir2cpp End-to-End Test Suite" << std::endl;
    std::cout << "============================" << std::endl;

    // 解析命令行参数
    FString CompilerRootPath = ".";
    FString TestCategory = "all";  // all, compiler, runtime, memorymode

    for (int i = 1; i < argc; ++i)
    {
        FString Arg = argv[i];
        if (Arg == "--root" && i + 1 < argc)
        {
            CompilerRootPath = argv[++i];
        }
        else if (Arg == "--category" && i + 1 < argc)
        {
            TestCategory = argv[++i];
        }
        else if (Arg == "--help")
        {
            std::cout << "Usage: ir2cpp_e2e_tests [options]" << std::endl;
            std::cout << "Options:" << std::endl;
            std::cout << "  --root <path>       Set project root path (default: .)" << std::endl;
            std::cout << "  --category <cat>    Run specific category (all, compiler, runtime, memorymode)" << std::endl;
            std::cout << "  --help              Show this help" << std::endl;
            return 0;
        }
    }

    // 初始化测试夹具
    FEndToEndFixture Fixture;
    if (!Fixture.InitializeCompiler(CompilerRootPath))
    {
        std::cerr << "Failed to initialize compiler" << std::endl;
        return 1;
    }

    if (!Fixture.InitializeRuntime())
    {
        std::cerr << "Failed to initialize runtime" << std::endl;
        return 1;
    }

    // 创建测试套件
    FTestSuite Suite("ir2cpp End-to-End Tests");

    // 根据类别注册测试
    if (TestCategory == "all" || TestCategory == "compiler")
    {
        RegisterCompilerTests(Suite, Fixture);
    }
    if (TestCategory == "all" || TestCategory == "runtime")
    {
        RegisterRuntimeTests(Suite, Fixture);
    }
    if (TestCategory == "all" || TestCategory == "memorymode")
    {
        RegisterMemoryModeTests(Suite, Fixture);
    }

    // 运行测试
    TArray<FTestResult> Results = Suite.RunAll();

    // 统计结果
    int32_t PassedCount = 0;
    int32_t FailedCount = 0;
    for (const auto& Result : Results)
    {
        if (Result.IsPassed())
        {
            ++PassedCount;
        }
        else
        {
            ++FailedCount;
        }
    }

    // 返回退出码
    return (FailedCount == 0) ? 0 : 1;
}

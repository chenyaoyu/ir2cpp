#include "ir2cpp/IrCompiler.h"
#include <iostream>
#include <string>

using namespace ir2cpp;

/**
 * 打印使用帮助
 */
void PrintUsage(const char* ProgramName)
{
    std::cout << "用法: " << ProgramName << " [选项] <输入DLL路径>" << std::endl;
    std::cout << "选项:" << std::endl;
    std::cout << "  -o <路径>         输出 .ir.dll 文件路径" << std::endl;
    std::cout << "  -s <路径>         添加程序集搜索路径（可多次指定）" << std::endl;
    std::cout << "  --no-opt          禁用 IR 优化" << std::endl;
    std::cout << "  --dhe             启用 DHE 差分混合执行模式" << std::endl;
    std::cout << "  --aot-hash <值>   指定 AOT 签名哈希（DHE 模式）" << std::endl;
    std::cout << "  -v                详细输出" << std::endl;
    std::cout << "  -h                显示帮助" << std::endl;
}

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        PrintUsage(argv[0]);
        return 1;
    }

    FIrCompiler::FCompileOptions Options;
    FString InputPath;

    for (int i = 1; i < argc; ++i)
    {
        FString Arg = argv[i];
        if (Arg == "-h" || Arg == "--help")
        {
            PrintUsage(argv[0]);
            return 0;
        }
        else if (Arg == "-o" && i + 1 < argc)
        {
            Options.OutputIrDllPath = argv[++i];
        }
        else if (Arg == "-s" && i + 1 < argc)
        {
            Options.SearchPaths.push_back(argv[++i]);
        }
        else if (Arg == "--no-opt")
        {
            Options.bEnableOptimization = false;
        }
        else if (Arg == "--dhe")
        {
            Options.bDheMode = true;
        }
        else if (Arg == "--aot-hash" && i + 1 < argc)
        {
            Options.AotSignatureHash = std::stoull(argv[++i]);
        }
        else if (Arg == "-v")
        {
            Options.bVerbose = true;
        }
        else if (Arg[0] != '-')
        {
            InputPath = Arg;
        }
    }

    if (InputPath.empty())
    {
        std::cerr << "错误：未指定输入 DLL 路径" << std::endl;
        return 1;
    }

    if (Options.OutputIrDllPath.empty())
    {
        Options.OutputIrDllPath = InputPath + ".ir.dll";
    }

    Options.bEnableOptimization = true;

    FIrCompiler Compiler;
    FIrCompiler::FCompileStats Stats;

    if (!Compiler.Compile(Options, Stats))
    {
        std::cerr << "编译失败" << std::endl;
        return 1;
    }

    std::cout << "编译成功" << std::endl;
    std::cout << "  类型: " << Stats.TypeCount << std::endl;
    std::cout << "  方法: " << Stats.MethodCount << std::endl;
    std::cout << "  字段: " << Stats.FieldCount << std::endl;
    std::cout << "  IR指令: " << Stats.IrInstructionCount << std::endl;
    std::cout << "  字符串: " << Stats.StringCount << std::endl;
    std::cout << "  输出大小: " << Stats.OutputFileSize << " 字节" << std::endl;
    std::cout << "  耗时: " << static_cast<int32_t>(Stats.CompileTimeMs) << " ms" << std::endl;

    return 0;
}

#pragma once

#include <string>
#include <vector>
#include <functional>
#include <iostream>
#include <cstdint>

namespace ir2cpp_tests
{
    /** 测试框架使用的字符串类型别名（避免依赖编译器/运行时命名空间） */
    using FString = std::string;

    /** 测试框架使用的数组类型别名 */
    template <typename T>
    using TArray = std::vector<T>;
    /**
     * 测试结果状态
     */
    enum class ETestStatus : uint8_t
    {
        Passed = 0,   // 测试通过
        Failed = 1,   // 测试失败
        Skipped = 2,  // 测试跳过
        Error = 3,    // 测试错误（非预期异常）
    };

    /**
     * 测试用例结果
     */
    struct FTestResult
    {
        FString TestName;           // 测试名称
        ETestStatus Status;         // 测试状态
        FString Message;            // 结果消息
        double DurationMs;          // 执行耗时（毫秒）

        /** 默认构造函数 */
        FTestResult()
            : Status(ETestStatus::Failed)
            , DurationMs(0.0)
        {
        }

        /** 判断是否通过 */
        bool IsPassed() const { return Status == ETestStatus::Passed; }
    };

    /**
     * 测试用例函数类型
     */
    using FTestFunc = std::function<bool(FString& OutMessage)>;

    /**
     * 测试用例定义
     */
    struct FTestCase
    {
        FString Name;               // 测试名称
        FString Category;           // 测试类别
        FTestFunc TestFunc;         // 测试函数
    };

    /**
     * 测试套件
     * 管理和执行一组测试用例
     */
    class FTestSuite
    {
    public:
        /** 构造函数 */
        FTestSuite(const FString& InSuiteName)
            : SuiteName_(InSuiteName)
        {
        }

        /** 注册测试用例 */
        void AddTest(const FString& Name, const FString& Category, FTestFunc Func)
        {
            TestCases_.push_back({ Name, Category, Func });
        }

        /** 运行所有测试用例 */
        TArray<FTestResult> RunAll()
        {
            TArray<FTestResult> Results;
            std::cout << "========================================" << std::endl;
            std::cout << "Running test suite: " << SuiteName_ << std::endl;
            std::cout << "Total tests: " << TestCases_.size() << std::endl;
            std::cout << "========================================" << std::endl;

            int32_t PassedCount = 0;
            int32_t FailedCount = 0;
            int32_t SkippedCount = 0;
            int32_t ErrorCount = 0;

            for (const auto& TestCase : TestCases_)
            {
                FTestResult Result;
                Result.TestName = TestCase.Name;

                std::cout << "[RUN    ] " << TestCase.Name << std::endl;

                try
                {
                    FString Message;
                    bool bPassed = TestCase.TestFunc(Message);
                    Result.Status = bPassed ? ETestStatus::Passed : ETestStatus::Failed;
                    Result.Message = Message;
                }
                catch (const std::exception& Ex)
                {
                    Result.Status = ETestStatus::Error;
                    Result.Message = "Exception: " + std::string(Ex.what());
                }
                catch (...)
                {
                    Result.Status = ETestStatus::Error;
                    Result.Message = "Unknown exception";
                }

                switch (Result.Status)
                {
                case ETestStatus::Passed:
                    ++PassedCount;
                    std::cout << "[  PASS ] " << TestCase.Name << std::endl;
                    break;
                case ETestStatus::Failed:
                    ++FailedCount;
                    std::cout << "[  FAIL ] " << TestCase.Name << " - " << Result.Message << std::endl;
                    break;
                case ETestStatus::Skipped:
                    ++SkippedCount;
                    std::cout << "[ SKIP  ] " << TestCase.Name << std::endl;
                    break;
                case ETestStatus::Error:
                    ++ErrorCount;
                    std::cout << "[ ERROR ] " << TestCase.Name << " - " << Result.Message << std::endl;
                    break;
                }

                Results.push_back(Result);
            }

            std::cout << "========================================" << std::endl;
            std::cout << "Results: " << PassedCount << " passed, " << FailedCount << " failed";
            if (SkippedCount > 0) std::cout << ", " << SkippedCount << " skipped";
            if (ErrorCount > 0) std::cout << ", " << ErrorCount << " errors";
            std::cout << std::endl;
            std::cout << "========================================" << std::endl;

            return Results;
        }

        /** 获取测试用例数量 */
        int32_t GetTestCount() const { return static_cast<int32_t>(TestCases_.size()); }

    private:
        FString SuiteName_;             // 套件名称
        TArray<FTestCase> TestCases_;   // 测试用例列表
    };

    /**
     * 断言辅助函数
     */
    namespace Assert
    {
        /** 断言相等 */
        template <typename T>
        bool AreEqual(const T& Expected, const T& Actual, FString& OutMessage)
        {
            if (Expected == Actual)
            {
                return true;
            }
            OutMessage = "Expected: " + std::to_string(Expected) + ", Actual: " + std::to_string(Actual);
            return false;
        }

        /** 断言相等（字符串特化） */
        inline bool AreEqualString(const FString& Expected, const FString& Actual, FString& OutMessage)
        {
            if (Expected == Actual)
            {
                return true;
            }
            OutMessage = "Expected: \"" + Expected + "\", Actual: \"" + Actual + "\"";
            return false;
        }

        /** 断言为真 */
        inline bool IsTrue(bool Condition, const FString& Message, FString& OutMessage)
        {
            if (Condition)
            {
                return true;
            }
            OutMessage = Message;
            return false;
        }

        /** 断言非空 */
        inline bool NotNull(const void* Ptr, const FString& Message, FString& OutMessage)
        {
            if (Ptr != nullptr)
            {
                return true;
            }
            OutMessage = Message;
            return false;
        }
    }

} // namespace ir2cpp_tests

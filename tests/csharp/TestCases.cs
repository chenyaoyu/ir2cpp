// ir2cpp 端到端测试用例：基础算术运算
// 此DLL包含简单的静态方法，用于验证IL→IR转换和解释执行的正确性
using System;

namespace Ir2cppTests
{
    /// <summary>
    /// 基础算术运算测试类
    /// </summary>
    public class Arithmetic
    {
        /// <summary>
        /// 两整数相加
        /// </summary>
        public static int Add(int a, int b)
        {
            return a + b;
        }

        /// <summary>
        /// 两整数相减
        /// </summary>
        public static int Subtract(int a, int b)
        {
            return a - b;
        }

        /// <summary>
        /// 两整数相乘
        /// </summary>
        public static int Multiply(int a, int b)
        {
            return a * b;
        }

        /// <summary>
        /// 两整数相除
        /// </summary>
        public static int Divide(int a, int b)
        {
            if (b == 0)
            {
                throw new DivideByZeroException();
            }
            return a / b;
        }

        /// <summary>
        /// 计算阶乘（递归）
        /// </summary>
        public static int Factorial(int n)
        {
            if (n <= 1)
            {
                return 1;
            }
            return n * Factorial(n - 1);
        }

        /// <summary>
        /// 计算斐波那契数列（递归）
        /// </summary>
        public static int Fibonacci(int n)
        {
            if (n <= 1)
            {
                return n;
            }
            return Fibonacci(n - 1) + Fibonacci(n - 2);
        }
    }

    /// <summary>
    /// 控制流测试类
    /// </summary>
    public class ControlFlow
    {
        /// <summary>
        /// 条件判断
        /// </summary>
        public static int Max(int a, int b)
        {
            if (a > b)
            {
                return a;
            }
            return b;
        }

        /// <summary>
        /// 循环求和
        /// </summary>
        public static int SumRange(int start, int end)
        {
            int sum = 0;
            for (int i = start; i < end; i++)
            {
                sum += i;
            }
            return sum;
        }

        /// <summary>
        /// switch分支
        /// </summary>
        public static string GetDayName(int day)
        {
            switch (day)
            {
                case 0: return "Sunday";
                case 1: return "Monday";
                case 2: return "Tuesday";
                case 3: return "Wednesday";
                case 4: return "Thursday";
                case 5: return "Friday";
                case 6: return "Saturday";
                default: return "Unknown";
            }
        }
    }

    /// <summary>
    /// 实例方法测试类
    /// </summary>
    public class Calculator
    {
        private int value;

        public Calculator(int initialValue)
        {
            this.value = initialValue;
        }

        public int GetValue()
        {
            return this.value;
        }

        public void Add(int delta)
        {
            this.value += delta;
        }

        public void Multiply(int factor)
        {
            this.value *= factor;
        }
    }
}

// ir2cpp DHE热更新测试用例
// 此DLL包含用于替换AOT方法的热更新版本，以及新增方法
using System;

namespace Ir2cppDheTests
{
    /// <summary>
    /// DHE热更新测试类
    /// 此类中的方法用于替换AOT版本，验证方法替换功能
    /// </summary>
    public class DheTestCases
    {
        /// <summary>
        /// 替换AOT版本的Add方法
        /// 原AOT版本：return a + b
        /// 热更新版本：return a + b + 100（添加偏移量以区分）
        /// </summary>
        public static int Add(int a, int b)
        {
            return a + b + 100;
        }

        /// <summary>
        /// 替换AOT版本的Multiply方法
        /// 原AOT版本：return a * b
        /// 热更新版本：return a * b * 2（加倍以区分）
        /// </summary>
        public static int Multiply(int a, int b)
        {
            return a * b * 2;
        }

        /// <summary>
        /// 新增方法：AOT版本中不存在
        /// 验证DHE新增方法功能
        /// </summary>
        public static int NewMethod(int x)
        {
            return x * x;
        }

        /// <summary>
        /// 替换AOT版本的虚方法
        /// 验证虚表修补功能
        /// </summary>
        public virtual int VirtualMethod(int input)
        {
            return input + 1000;
        }
    }

    /// <summary>
    /// DHE虚方法测试类
    /// 用于验证虚方法替换和虚表修补
    /// </summary>
    public class VirtualTestBase
    {
        /// <summary>
        /// 可被替换的虚方法
        /// </summary>
        public virtual int Calculate(int value)
        {
            return value;
        }
    }

    /// <summary>
    /// DHE热更新派生类
    /// 替换基类的虚方法实现
    /// </summary>
    public class VirtualTestDerived : VirtualTestBase
    {
        /// <summary>
        /// 热更新版本的虚方法实现
        /// </summary>
        public override int Calculate(int value)
        {
            return value * 10;
        }
    }
}

#pragma once

#include "IrPlatform.h"
#include "DllFormat.h"

namespace ir2cpp_runtime
{

    /**
     * 版本校验器
     * 验证热更新DLL与当前AOT构建的兼容性，
     * 通过比较AOT方法签名哈希确保热更新代码与AOT基座一致
     */
    class FIrVersionChecker
    {
    public:
        /**
         * 计算当前AOT方法签名的哈希值
         * 基于所有已注册AOT方法的签名信息计算哈希，
         * 用于与热更新DLL中记录的AOT签名进行比对
         * @return AOT签名哈希值
         */
        uint64_t ComputeAotSignatureHash();

        /**
         * 校验DLL与当前AOT构建的兼容性
         * 比较DLL头中的AotSignatureHash与当前运行时的AOT哈希
         * @param Header DLL文件头
         * @return true表示兼容
         */
        bool VerifyDllCompatibility(const FIrpDllHeader& Header);

        /**
         * 设置期望的AOT签名哈希
         * @param Hash AOT签名哈希值
         */
        void SetAotSignatureHash(uint64_t Hash);

        /**
         * 获取当前AOT签名哈希
         * @return AOT签名哈希值
         */
        uint64_t GetAotSignatureHash();

    private:
        /** 当前AOT签名哈希值 */
        uint64_t AotSignatureHash_ = 0;
    };

} // namespace ir2cpp_runtime

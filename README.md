# ir2cpp - IR-based C++ Hot Update Compiler

## 项目简介

ir2cpp 是一个基于中间表示（IR）的 C++ 热更新编译器系统，专为 Unity 和 Unreal Engine 游戏引擎设计。它将 IL/DLL 代码编译为自定义的 IR 格式（`.ir.dll`），通过运行时解释器执行，实现游戏逻辑的热更新功能。

## 核心特性

- **跨引擎支持**：同时支持 Unity (u3d) 和 Unreal Engine (ue) 两大主流游戏引擎
- **IR 中间表示**：使用栈式 IR 指令集，便于优化和跨平台执行
- **完整运行时**：包含解释器、异常处理、GC 集成、反射桥接等完整运行时支持
- **热更新能力**：支持 DHE（差分混合执行）模式和增量编译
- **线程安全**：运行时组件具备完善的线程安全保护
- **UE 反射集成**：与 Unreal Engine 的反射系统深度集成

## 项目结构

```
ir2cpp_compiler/
├── CMakeLists.txt              # 主构建配置
├── il2cpp/                     # IL2CPP 工具链依赖
├── ir2cpp_u3d/                 # Unity 编译器模块
│   ├── CMakeLists.txt
│   └── src/
│       ├── main.cpp            # 编译器入口
│       ├── IlParser.cpp        # IL 解析器
│       ├── IrCompiler.cpp      # IR 编译器核心
│       ├── IrOptimizer.cpp     # IR 优化器
│       ├── IrSerializer.cpp    # IR 序列化器
│       └── DllPackager.cpp     # DLL 打包器
│       └── ...
├── ir2cpp_rt_u3d/              # Unity 运行时模块
├── ir2cpp_ue/                  # Unreal Engine 编译器插件
│   ├── Ir2Cpp.uplugin          # UE 插件描述
│   ├── Ir2Cpp.Build.cs         # UE 构建配置
│   ├── ClangParser.cpp         # C++ 源码解析
│   ├── IrGenerator.cpp         # IR 生成器
│   ├── StatementParser.cpp     # 语句解析器
│   └── ...
├── ir2cpp_rt_ue/               # Unreal Engine 运行时插件
│   ├── Ir2CppRuntime.uplugin   # UE 运行时插件描述
│   ├── Interpreter.cpp         # IR 解释器
│   ├── HotUpdateManager.cpp    # 热更新管理
│   ├── GCIntegration.cpp       # GC 集成
│   ├── ReflectionBridge.cpp    # UE 反射桥接
│   └── ...
├── tests/                      # 测试套件
│   ├── EndToEndTests.cpp       # 端到端测试
│   ├── DheTests.cpp            # DHE 模式测试
│   └── ...
├── docs/                       # 开发文档
│   ├── ir2cpp-phase2-notes.md  # Phase 2 实施笔记
│   ├── ir2cpp-u3d-phase*.md    # Unity 模块开发笔记
│   ├── ir2cpp-ue-phase*.md     # UE 模块开发笔记
│   └── ...
└── 3rd/                        # 第三方依赖
```

## 编译管线

### Unity 编译管线

```
IL/DLL 输入
  → IlParser (IL 解析)
  → IlToIrConverter (IL → IR 转换)
  → IrOptimizer (IR 优化)
  → IrSerializer (IR 序列化)
  → DllPackager (打包为 .ir.dll)
```

### Unreal Engine 编译管线

```
C++ 源码
  → ClangParser (文本解析 + StatementParser 结构化语句解析)
  → TypeExtractor (类型定义提取)
  → FieldExtractor (字段定义提取)
  → MethodExtractor (方法定义提取)
  → IrGenerator (栈式 IR 生成)
  → IrTransform (栈→寄存器 IR)
  → IrOptimizer (IR 优化)
  → DllPackager (打包为 .ir.dll)
```

## 运行时架构

```
.ir.dll 文件
  → MetadataLoader (反序列化)
  → TypeRegistry / MethodRegistry / FieldRegistry (注册)
  → Interpreter (执行)
      ├── InstHandlers (指令处理器)
      ├── CallDispatcher (调用分派)
      └── StackFrame (栈帧管理)
  → GCIntegration (垃圾回收)
  → ReflectionBridge (UE 反射桥接)
  → HotUpdateManager (热更新管理)
  → ThreadSafety (线程安全锁)
```

## 构建方法

### 使用 CMake 构建（Unity 版本）

```bash
cmake -B build -S . -DIR2CPP_BUILD_TESTS=ON
cmake --build build --config Release
```

构建选项：
- `IR2CPP_BUILD_TESTS`：构建端到端测试（默认 ON）
- `IR2CPP_BUILD_COMPILER`：构建编译器（默认 ON）
- `IR2CPP_BUILD_RUNTIME`：构建运行时（默认 ON）

### Unreal Engine 插件构建

将 `ir2cpp_ue` 和 `ir2cpp_rt_ue` 目录复制到 UE 项目的 `Plugins/` 目录下，UE 的构建系统会自动处理。

## 使用方法

### 编译器命令行

```bash
ir2cpp_compiler [选项] <输入DLL路径>

选项:
  -o <路径>         输出 .ir.dll 文件路径
  -s <路径>         添加程序集搜索路径（可多次指定）
  --no-opt          禁用 IR 优化
  --dhe             启用 DHE 差分混合执行模式
  --aot-hash <值>   指定 AOT 签名哈希（DHE 模式）
  -v                详细输出
  -h                显示帮助
```

## IR 指令集

IR 操作码使用 16 位编码，高 8 位为类别，低 8 位为类别内序号：

| 类别 | 编码范围 | 说明 |
|------|----------|------|
| 0x01xx | 常量载入 | IntLiteral, FloatLiteral, StringLiteral 等 |
| 0x02xx | 算术运算 | Add, Sub, Mul, Div, Mod 等 |
| 0x03xx | 位运算 | And, Or, Xor, Not, Shift 等 |
| 0x04xx | 比较运算 | Eq, Ne, Lt, Gt, Le, Ge 等 |
| 0x05xx | 类型转换 | Cast, Conv 等 |
| 0x06xx | 变量读写 | LdLoc, StLoc, LdArg, StArg 等 |
| 0x07xx | 对象操作 | NewObj, LdFld, StFld, LdFlda 等 |
| 0x08xx | 方法调用 | Call, CallVirt, NewObj, UeSpawn 等 |
| 0x09xx | 控制流 | Br, BrTrue, BrFalse, Ret 等 |
| 0x0Axx | 类型操作 | IsInst, CastClass 等 |
| 0x0Bxx | 数组操作 | NewArr, LdElem, StElem 等 |
| 0x0Cxx | 间接访问 | LdInd, StInd 等 |
| 0x0Dxx | 异常处理 | Throw, Leave, EndFilter 等 |
| 0x0Exx | Unreal 特有 | UeCall, UeGetReflected, UeBindDelegate 等 |

## 核心模块说明

### 编译器端

| 模块 | 功能 |
|------|------|
| IlParser | IL 指令解析（Unity 版本） |
| ClangParser | C++ 源码文本解析（UE 版本） |
| StatementParser | 结构化语句解析（递归下降解析器） |
| TypeExtractor | 类/结构体类型定义提取 |
| FieldExtractor | UPROPERTY 字段定义提取 |
| MethodExtractor | UFUNCTION 方法定义提取 |
| IrGenerator | 栈式 IR 生成 |
| IrOptimizer | IR 优化（死代码消除、常量折叠等） |
| DllPackager | 打包为 .ir.dll 二进制格式 |

### 运行时端

| 模块 | 功能 |
|------|------|
| Interpreter | IR 指令解释执行 |
| InstHandlers | 各类指令处理器 |
| CallDispatcher | 方法调用分派（AOT/IR 混合） |
| GCIntegration | UE GC 系统集成 |
| ReflectionBridge | UE 反射系统桥接 |
| HotUpdateManager | 热更新 DLL 加载/卸载管理 |
| ThreadSafety | 线程安全临界区锁 |

## 开发文档

详细的设计文档和实施笔记位于 `docs/` 目录：

- `ir2cpp-phase2-notes.md` - Phase 2 核心架构笔记
- `ir2cpp-u3d-phase*.md` - Unity 模块各阶段开发笔记
- `ir2cpp-ue-phase*.md` - Unreal Engine 模块各阶段开发笔记

## 技术要求

- C++17 或更高版本
- CMake 3.16+
- Unreal Engine 5.x（UE 版本）
- MSVC / GCC / Clang 编译器支持

## 作者

chenyaoyu

## 许可证

本项目为私有项目，未经授权不得使用。

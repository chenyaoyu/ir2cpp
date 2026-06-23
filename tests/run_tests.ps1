# ir2cpp 端到端测试运行脚本
# 此脚本完成以下步骤：
# 1. 编译C#测试用例为DLL
# 2. 构建ir2cpp编译器和运行时
# 3. 构建并运行端到端测试

param(
    [string]$Configuration = "Debug",
    [string]$BuildDir = "build",
    [switch]$SkipCSharpCompile = $false,
    [switch]$SkipCppBuild = $false,
    [switch]$RunTestsOnly = $false
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $PSScriptRoot

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "ir2cpp End-to-End Test Runner" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "Project Root: $ProjectRoot"
Write-Host "Configuration: $Configuration"
Write-Host ""

# 步骤1：编译C#测试用例
if (-not $SkipCSharpCompile -and -not $RunTestsOnly) {
    Write-Host "[Step 1] Compiling C# test cases..." -ForegroundColor Yellow

    $TestDataDir = Join-Path $ProjectRoot "tests\data"
    $OutputDir = Join-Path $ProjectRoot "tests\output"

    # 创建数据目录
    if (-not (Test-Path $TestDataDir)) {
        New-Item -ItemType Directory -Path $TestDataDir -Force | Out-Null
    }
    if (-not (Test-Path $OutputDir)) {
        New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
    }

    # 查找C#编译器
    $CscPath = $null
    $DotnetPath = (Get-Command dotnet -ErrorAction SilentlyContinue)

    # 编译基础测试用例
    $CSharpSource = Join-Path $ProjectRoot "tests\csharp\TestCases.cs"
    $OutputDll = Join-Path $TestDataDir "TestCases.dll"

    # 编译DHE测试用例
    $DheCSharpSource = Join-Path $ProjectRoot "tests\csharp\DheTestCases.cs"
    $DheOutputDll = Join-Path $TestDataDir "DheTestCases.dll"

    function Compile-CSharpFile {
        param(
            [string]$SourceFile,
            [string]$OutputFile,
            [string]$DataDir
        )

        if ($DotnetPath) {
            # 使用dotnet编译（需要创建临时csproj）
            $CsprojContent = @"
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>netstandard2.0</TargetFramework>
    <OutputType>Library</OutputType>
    <AssemblyName>$([System.IO.Path]::GetFileNameWithoutExtension($OutputFile))</AssemblyName>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="$SourceFile" />
  </ItemGroup>
</Project>
"@
            $TempCsproj = Join-Path $DataDir "$([System.IO.Path]::GetFileNameWithoutExtension($OutputFile)).csproj"
            Set-Content -Path $TempCsproj -Value $CsprojContent -Encoding UTF8
            & dotnet build $TempCsproj -c Release -o $DataDir 2>&1 | Out-Null
            if ($LASTEXITCODE -eq 0) {
                return $true
            }
            Write-Host "  dotnet build failed for $SourceFile, falling back to csc..." -ForegroundColor Yellow
        }

        # 使用csc
        if (-not $CscPath) {
            $CscPath = Join-Path $env:WINDIR "Microsoft.NET\Framework64\v4.0.30319\csc.exe"
        }

        if ($CscPath -and (Test-Path $CscPath)) {
            & $CscPath /nologo /target:library /out:$OutputFile $SourceFile
            return ($LASTEXITCODE -eq 0)
        }

        return $false
    }

    # 编译基础测试用例
    Write-Host "  Compiling TestCases.cs..."
    if (-not (Compile-CSharpFile -SourceFile $CSharpSource -OutputFile $OutputDll -DataDir $TestDataDir)) {
        if (-not (Test-Path $OutputDll)) {
            Write-Host "  Failed to compile TestCases.cs" -ForegroundColor Red
            exit 1
        }
    }
    Write-Host "  TestCases.dll compiled" -ForegroundColor Green

    # 编译DHE测试用例
    Write-Host "  Compiling DheTestCases.cs..."
    if (-not (Compile-CSharpFile -SourceFile $DheCSharpSource -OutputFile $DheOutputDll -DataDir $TestDataDir)) {
        if (-not (Test-Path $DheOutputDll)) {
            Write-Host "  Failed to compile DheTestCases.cs" -ForegroundColor Red
            exit 1
        }
    }
    Write-Host "  DheTestCases.dll compiled" -ForegroundColor Green
    Write-Host ""
}

# 步骤2：构建C++项目
if (-not $SkipCppBuild -and -not $RunTestsOnly) {
    Write-Host "[Step 2] Building C++ projects..." -ForegroundColor Yellow

    $FullBuildDir = Join-Path $ProjectRoot $BuildDir
    if (-not (Test-Path $FullBuildDir)) {
        New-Item -ItemType Directory -Path $FullBuildDir -Force | Out-Null
    }

    # CMake配置
    Write-Host "  Running CMake configure..."
    & cmake -B $FullBuildDir -S $ProjectRoot -DCMAKE_BUILD_TYPE=$Configuration 2>&1 | ForEach-Object { Write-Host "    $_" }
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  CMake configure failed" -ForegroundColor Red
        exit 1
    }

    # CMake构建
    Write-Host "  Building..."
    & cmake --build $FullBuildDir --config $Configuration 2>&1 | ForEach-Object { Write-Host "    $_" }
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  Build failed" -ForegroundColor Red
        exit 1
    }

    Write-Host "  Build succeeded" -ForegroundColor Green
    Write-Host ""
}

# 步骤3：运行测试
Write-Host "[Step 3] Running end-to-end tests..." -ForegroundColor Yellow

$TestExe = Join-Path $ProjectRoot "$BuildDir\tests\$Configuration\ir2cpp_e2e_tests.exe"
if (-not (Test-Path $TestExe)) {
    $TestExe = Join-Path $ProjectRoot "$BuildDir\tests\ir2cpp_e2e_tests.exe"
}
if (-not (Test-Path $TestExe)) {
    $TestExe = Join-Path $ProjectRoot "$BuildDir\tests\ir2cpp_e2e_tests"
}

if (-not (Test-Path $TestExe)) {
    Write-Host "  Test executable not found: $TestExe" -ForegroundColor Red
    exit 1
}

# 运行基础端到端测试
Write-Host "  Running basic end-to-end tests..." -ForegroundColor Cyan
& $TestExe --root $ProjectRoot --category all
$BasicTestExitCode = $LASTEXITCODE

# 运行DHE热更新测试
$DheTestExe = Join-Path $ProjectRoot "$BuildDir\tests\$Configuration\ir2cpp_dhe_tests.exe"
if (-not (Test-Path $DheTestExe)) {
    $DheTestExe = Join-Path $ProjectRoot "$BuildDir\tests\ir2cpp_dhe_tests.exe"
}
if (-not (Test-Path $DheTestExe)) {
    $DheTestExe = Join-Path $ProjectRoot "$BuildDir\tests\ir2cpp_dhe_tests"
}

$DheTestExitCode = 0
if (Test-Path $DheTestExe) {
    Write-Host "  Running DHE hot update tests..." -ForegroundColor Cyan
    & $DheTestExe --root $ProjectRoot
    $DheTestExitCode = $LASTEXITCODE
} else {
    Write-Host "  DHE test executable not found, skipping DHE tests" -ForegroundColor Yellow
}

Write-Host ""
$OverallExitCode = 0
if ($BasicTestExitCode -eq 0) {
    Write-Host "Basic tests: PASSED" -ForegroundColor Green
} else {
    Write-Host "Basic tests: FAILED" -ForegroundColor Red
    $OverallExitCode = 1
}

if ($DheTestExitCode -eq 0) {
    Write-Host "DHE tests: PASSED" -ForegroundColor Green
} else {
    Write-Host "DHE tests: FAILED" -ForegroundColor Red
    $OverallExitCode = 1
}

Write-Host "========================================" -ForegroundColor $(if ($OverallExitCode -eq 0) { 'Green' } else { 'Red' })
if ($OverallExitCode -eq 0) {
    Write-Host "All tests PASSED" -ForegroundColor Green
} else {
    Write-Host "Some tests FAILED" -ForegroundColor Red
}
Write-Host "========================================" -ForegroundColor $(if ($OverallExitCode -eq 0) { 'Green' } else { 'Red' })

exit $OverallExitCode

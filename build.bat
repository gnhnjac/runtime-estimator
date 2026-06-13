@echo off
setlocal enabledelayedexpansion

echo ==============================================
echo  Profile-Guided Tracing Runtime Build Script
echo ==============================================

:: Find LLVM Installation Path
if exist "C:\LLVM\bin" (
    set "LLVM_ROOT=C:\LLVM"
    set "PATH=C:\LLVM\bin;!PATH!"
    echo [INFO] LLVM found at C:\LLVM
) else if exist "C:\Program Files\LLVM\bin" (
    set "LLVM_ROOT=C:\Program Files\LLVM"
    set "PATH=C:\Program Files\LLVM\bin;!PATH!"
    echo [INFO] LLVM found at C:\Program Files\LLVM
) else (
    echo [WARNING] LLVM was not found in standard directories. Defaulting LLVM_ROOT to C:\LLVM.
    set "LLVM_ROOT=C:\LLVM"
)

:: Recreate build folder to ensure clean CMake cache
if exist build (
    rmdir /s /q build
)
mkdir build
mkdir build\Release

cd build

echo.
echo [1/3] Configuring project with CMake...
if exist "!LLVM_ROOT!\lib\cmake\llvm" (
    cmake -DLLVM_DIR="!LLVM_ROOT!/lib/cmake/llvm" ..
) else (
    cmake ..
)
if %errorlevel% neq 0 (
    echo [ERROR] CMake configuration failed.
    cd ..
    exit /b 1
)

echo.
echo [2/3] Building Runtime Tracker static library...
cmake --build . --config Release
if %errorlevel% neq 0 (
    echo [ERROR] CMake build failed.
    cd ..
    exit /b 1
)

cd ..

echo.
echo [2.5/3] Compiling LLVM Pass (EtaPass.dll) with Clang and LLD...

echo Compiling EtaPass.cpp to object file...
clang.exe -c -std=c++17 -fms-runtime-lib=dll -I "!LLVM_ROOT!\include" -D_GNU_SOURCE -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS -D_CRT_SECURE_NO_WARNINGS -O2 src/EtaPass.cpp -o build/EtaPass.obj
if %errorlevel% neq 0 (
    echo [ERROR] Compilation of EtaPass.obj failed.
    exit /b 1
)

echo Copying and stripping LLVM static libraries...
python src/strip_mismatch.py "!LLVM_ROOT!"
if %errorlevel% neq 0 (
    echo [ERROR] Stripping LLVM libraries failed.
    exit /b 1
)

echo Linking EtaPass.dll...
clang.exe -shared -fms-runtime-lib=dll -Xlinker /FORCE:MULTIPLE -Xlinker /NODEFAULTLIB:libcmt -Xlinker /NODEFAULTLIB:libcpmt build/EtaPass.obj build/LLVMCore.lib build/LLVMSupport.lib build/LLVMDemangle.lib build/LLVMBinaryFormat.lib build/LLVMAnalysis.lib build/LLVMTransformUtils.lib build/LLVMTargetParser.lib build/LLVMRemarks.lib build/LLVMBitstreamReader.lib -lntdll -ladvapi32 -o build/Release/EtaPass.dll
if %errorlevel% neq 0 (
    echo [ERROR] Linking of EtaPass.dll failed.
    exit /b 1
)
echo [SUCCESS] EtaPass.dll compiled and linked successfully!


echo Build successfully completed!


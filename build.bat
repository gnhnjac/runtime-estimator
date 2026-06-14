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

if exist build (
    rmdir /s /q build
)
mkdir build

cd build

echo.
echo [1/2] Configuring project with CMake...
cmake -DLLVM_ROOT="!LLVM_ROOT!" ..
if %errorlevel% neq 0 (
    echo [ERROR] CMake configuration failed.
    cd ..
    exit /b 1
)

echo.
echo [2/2] Building project...
cmake --build . --config Release
if %errorlevel% neq 0 (
    echo [ERROR] CMake build failed.
    cd ..
    exit /b 1
)

cd ..
echo [SUCCESS] Build successfully completed!

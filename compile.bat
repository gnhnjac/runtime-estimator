@echo off
if "%~1"=="" (
    echo Usage: compile.bat ^<source_file.c^>
    exit /b 1
)
set "SRC=%~1"
set "OUT=%~n1.exe"

set "DLL_PATH="
set "LIB_PATH="

if exist "build\Release\EtaPass.dll" (
    set "DLL_PATH=build\Release\EtaPass.dll"
    set "LIB_PATH=build\Release\RuntimeTracker.lib"
) else if exist "build\EtaPass.dll" (
    set "DLL_PATH=build\EtaPass.dll"
    set "LIB_PATH=build\RuntimeTracker.lib"
) else (
    echo [ERROR] Build files not found. Please run build.bat first.
    exit /b 1
)

C:\LLVM\bin\clang.exe -g "-fpass-plugin=%DLL_PATH%" "%SRC%" "%LIB_PATH%" -o "build\%OUT%"
if %errorlevel% equ 0 (
    echo [SUCCESS] Compiled to build/%OUT%
)

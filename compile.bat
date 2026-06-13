@echo off
if "%~1"=="" (
    echo Usage: compile.bat ^<source_file.c^>
    exit /b 1
)
set "SRC=%~1"
set "OUT=%~n1.exe"
if not exist build mkdir build
C:\LLVM\bin\clang.exe -g "-fpass-plugin=build/Release/EtaPass.dll" "%SRC%" build/Release/RuntimeTracker.lib -o "build/%OUT%"
if %errorlevel% equ 0 (
    echo [SUCCESS] Compiled to build/%OUT%
)

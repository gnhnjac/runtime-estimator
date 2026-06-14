#!/bin/bash
set -e

echo "=============================================="
echo " Profile-Guided Tracing Runtime Build Script  "
echo "=============================================="

# Check if LLVM is installed
if ! command -v llvm-config &> /dev/null; then
    echo "[WARNING] llvm-config not found in PATH. CMake will try to auto-locate LLVM."
fi

rm -rf build
mkdir build
cd build

echo ""
echo "[1/2] Configuring project with CMake..."
cmake -DCMAKE_BUILD_TYPE=Release ..

echo ""
echo "[2/2] Building project..."
cmake --build . --config Release

cd ..
echo "[SUCCESS] Build successfully completed!"

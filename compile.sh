#!/bin/bash
if [ -z "$1" ]; then
    echo "Usage: ./compile.sh <source_file.c>"
    exit 1
fi

SRC="$1"
FILENAME=$(basename -- "$SRC")
OUT="${FILENAME%.*}.out"

if [ -f "build/EtaPass.so" ]; then
    DLL_PATH="build/EtaPass.so"
    LIB_PATH="build/libRuntimeTracker.a"
else
    echo "[ERROR] Build files not found. Please run ./build.sh first."
    exit 1
fi

clang -g -fpass-plugin="$DLL_PATH" "$SRC" "$LIB_PATH" -lpthread -o "build/$OUT"
if [ $? -eq 0 ]; then
    echo "[SUCCESS] Compiled to build/$OUT"
fi

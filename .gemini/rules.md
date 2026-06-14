# Project Execution & Debugging Rules

This document outlines key engineering constraints, bug patterns, and solutions identified during the development of the Profile-Guided Runtime Estimator.

## 1. Execution Guidelines

### Do Not Run Infinite Loops Synchronously
- Do **NOT** run instrumented binaries containing infinite loops (e.g. `build\test_loop.exe`) synchronously in the shell. This will hang the execution task.
- Always run infinite loop tests as background tasks or specify a finite loop bounds parameter if supported.
- Always clean up (kill) background loops as soon as telemetry is captured.

---

## 2. LLVM Pass & Compiler Bug Patterns

### Dynamic Pass DLL Key Mismatch (Windows Host Hang)
- **Problem**: Querying analysis results from the compiler host's `FunctionAnalysisManager` (e.g., `LoopAnalysis`) using key addresses (like `LoopAnalysis::Key`) from inside a dynamically loaded pass DLL (`EtaPass.dll`) causes a lookup failure. This happens because the static key variables are instantiated separately in the DLL and the compiler host. The mismatch, combined with different exception runtimes, causes `clang.exe` to loop/hang infinitely.
- **Solution**: Avoid querying host analysis managers inside dynamic pass DLLs on Windows. Instead, implement self-contained, local analyses (such as a Depth-First Search traversal to identify loop headers and back-edges).

### Interprocedural Telemetry Recursion (Stack Overflow)
- **Problem**: When a pass instruments every basic block, it can instrument compiler-inlined standard library and runtime helper functions (like `_vfprintf_l`). If the telemetry library calls standard I/O functions (like `fprintf`), these calls resolve to the instrumented helper, causing infinite recursion:
  `update_runtime_eta` -> `fprintf` -> `_vfprintf_l` (instrumented) -> `update_runtime_eta`
  This leads to immediate stack overflow (`0xC00000FD`).
- **Solution**: Explicitly filter out standard library and helper functions:
  - Skip functions with `linkonce_odr`, `weak`, or `available_externally` linkage.
  - Skip functions starting with an underscore `_`.
  - Skip known standard print/file functions (`printf`, `fprintf`, `sprintf`, `exit`, etc.).

### Optimizer Callbacks and Instruction Form Mismatches (Clang Crashes)
- **Problem**: Injecting complex control flow instructions (like dynamic loop bound difference calculations) during optimization pass callbacks (e.g. `registerOptimizerLastEPCallback`) at optimization levels lower than `-O1` causes compiler crashes. The optimizer expects the code to be in a specific form (like PHI nodes/SSA representation via `mem2reg`), which is not generated at `-O0`.
- **Solution**: Compile target binaries at `-O0` using early Pipeline Start callbacks (`registerPipelineStartEPCallback`) for simple, non-optimizing instrumentation, and avoid injecting complex induction variable comparisons unless compiling with optimizations enabled.

---

## 3. MSVC Link-Time Runtime Conflicts

### CRT Mismatches
- **Problem**: Compiling LLVM pass plugins on Windows can result in linker conflicts due to standard library configuration mismatches (e.g. mixing statically-linked LLVM libraries with dynamic MSVC runtimes).
- **Solution**: Configure the project's `CMakeLists.txt` to automatically search for LLVM and use helper scripts (like `strip_mismatch.py`) to strip conflicting runtime library tags from LLVM objects during the configuration phase.

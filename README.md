# Profile-Guided Control-Flow Runtime Estimator

A cross-platform LLVM-based profile-guided instrumentation framework and real-time telemetry system that analyzes control-flow graphs (CFGs), profiles block execution durations, and estimates remaining program execution time (ETA) dynamically.

The system consists of three main components:
1. **`EtaPass` (LLVM Pass Plugin)**: Statically analyzes function control-flow, detects loop headers, extracts static trip counts from LLVM IR predicates, and injects entry/exit and edge-tracking telemetry hooks.
2. **`RuntimeTracker` (C Telemetry Library)**: Records basic block execution weights (in CPU cycles using `RDTSC`), counts branch transitions, maintains rolling averages, filters scheduling/OS noise via outlier clamping, and solves the expected-value ETA using a probability-weighted path traversal algorithm.
3. **`Telemetry Viewer` (HTML/JS Web Interface)**: Renders the active control-flow graph dynamically, color-codes executing nodes, provides function-level collapsing/grouping, and shows real-time remaining ETA.

---

## Features

- **Static IR Loop Analysis**: Automatically resolves simple induction variables and loop bounds to extract constant loop iteration counts directly from the LLVM IR.
- **Dynamic Expected-Value ETA**: Calculates remaining cycles using an expected-value algorithm running across registered branch transition probabilities on the active CFG.
- **Outlier Filtering & Inertia**: Prevents context-switches or OS interrupts from corrupting loop/block timing using clamping, combined with a progressive rolling-average algorithm.
- **Interactive Web Visualization**: Collapsible/expandable function node grouping, dynamic edge frequency/probability visualization, and live node tracking.
- **Cross-Platform Compatibility**: Fully supports Windows (MSVC runtime via Clang/LLD) and Linux (POSIX threads and timers).

---

## Directory Structure

```
├── src/
│   ├── EtaPass.cpp            # LLVM Pass Instrumentation Plugin
│   ├── RuntimeTracker.c       # C Telemetry runtime library implementation
│   ├── RuntimeTracker.h       # Telemetry library public header
│   ├── strip_mismatch.py      # Python utility to resolve Windows MSVC CRT library conflicts
│   └── telemetry_viewer.html  # Live web visualization dashboard
├── tests/
│   ├── test_simple.c          # Simple application demonstrating conditional branching
│   ├── test_loop_finite.c     # Pre-determined finite loop test
│   ├── test_math.c            # Heavy mathematical loop delays
│   └── test_loop.c            # Infinite loop testing template
├── CMakeLists.txt             # Cross-platform CMake configuration
├── build.bat / build.sh       # Native build orchestration scripts for Windows and Linux
├── compile.bat / compile.sh   # Native test compilation utilities
└── server.py                  # Live web socket telemetry synchronization server
```

---

## Requirements

- **CMake**: version 3.15 or newer
- **LLVM & Clang**: version 15.0 or newer
- **Python**: version 3.x (with `websockets` package for live telemetry)
- **C Compiler**: Clang (recommended) or MSVC

---

## Build Instructions

### Windows

1. Ensure LLVM is installed (default path: `C:\LLVM` or `C:\Program Files\LLVM`).
2. Run the build batch script:
   ```cmd
   build.bat
   ```
   *Note: This automatically invokes CMake, detects LLVM, copies and strips required LLVM static library mismatches to prevent link-time conflicts (LNK2038), and compiles `RuntimeTracker.lib` and `EtaPass.dll` in the `build/` directory.*

### Linux

1. Ensure LLVM and Clang are installed (`sudo apt install llvm clang cmake`).
2. Run the build shell script:
   ```bash
   chmod +x build.sh compile.sh
   ./build.sh
   ```
   *Note: This configures the project using CMake and compiles `libRuntimeTracker.a` and `EtaPass.so` in the `build/` directory.*

---

## Compiling and Instrumenting a C File

Once built, you can compile and instrument any standard C application using the provided compilation helpers:

### Windows
```cmd
compile.bat tests\test_simple.c
```

### Linux
```bash
./compile.sh tests/test_simple.c
```

Both compile the instrumented executable into the `build/` directory (e.g. `build/test_simple.exe` or `build/test_simple.out`).

---

## Live Telemetry Visualization

To view the live CFG and ETA calculation as your program executes:

1. Install Python dependencies:
   ```bash
   pip install websockets
   ```
2. Start the telemetry server:
   ```bash
   python server.py
   ```
3. Open `src/telemetry_viewer.html` in your web browser.
4. Run your compiled program from the terminal (e.g., `build\test_simple.exe 1` or `build/test_simple.out 1`).
5. Observe the live CFG node highlight, edge probabilities, and real-time ETA updates.

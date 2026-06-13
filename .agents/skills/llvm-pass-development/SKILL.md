---
name: llvm-pass-development
description: >-
  Detailed guidelines and troubleshooting protocols for developing LLVM New Pass Manager IR instrumentation passes on Windows. Focuses on link-time runtime conflicts (CRT), recursive instrumentation safety (stack overflow), debug location (line number) mapping, and control-flow analysis without host dependencies.
---

# LLVM Pass Development Skill

This skill provides a reference sheet for developing and debugging LLVM IR instrumentation passes, particularly on Windows, to avoid compilation hangs, runtime stack overflows, and visual reporting errors.

## 1. Link-Time CRT Runtime Conflicts (LNK2038 / MSVC Linker)

### The Problem
Official LLVM Windows binaries are typically built using the static C Runtime Library (`/MT`). If your dynamic pass DLL is built with the dynamic library (`/MD`), linking LLVM static support libraries (such as `LLVMCore.lib` or `LLVMSupport.lib`) triggers linker mismatch errors:
`LNK2038: mismatch detected for 'RuntimeLibrary': value 'MT_StaticRelease' doesn't match value 'MD_DynamicRelease'`

### The Solution
Use `clang.exe` as the compiler and linker interface. Use dynamic library resolution and tell LLD to ignore default static libraries and allow multiple symbols:
1. Pass `-fms-runtime-lib=dll` to compile with dynamic runtime linkages.
2. Pass linker flags to override static CRT helpers:
   - `-Xlinker /FORCE:MULTIPLE` (Forces dynamic library linking despite duplicated symbols)
   - `-Xlinker /NODEFAULTLIB:libcmt` (Ignores static CRT release)
   - `-Xlinker /NODEFAULTLIB:libcpmt` (Ignores static C++ standard library release)

**Compilation Template**:
```cmd
clang.exe -shared -fms-runtime-lib=dll -Xlinker /FORCE:MULTIPLE -Xlinker /NODEFAULTLIB:libcmt -Xlinker /NODEFAULTLIB:libcpmt build/EtaPass.obj [LLVM_libs] -o build/Release/EtaPass.dll
```

---

## 2. Recursive Instrumentation Safety (Stack Overflow `0xC00000FD`)

### The Problem
If your LLVM pass instruments functions inlined from standard headers (like `_vfprintf_l` or other COMDAT helpers), these functions will call your telemetry runtime. However, when your telemetry runtime library calls `fprintf` to write JSON or log data, it will resolve to the instrumented version. This creates an infinite recursive loop:
`update_runtime_eta` -> `fprintf` -> `_vfprintf_l` (instrumented) -> `update_runtime_eta` -> ... -> Stack Overflow.

### The Solution
Implement strict filtering in the LLVM Pass iteration loop:
1. **Skip Weak/Inlined Linkages**: Do not instrument any function with `linkonce_odr`, `weak`, or `available_externally` linkage. This automatically excludes inlined standard library helpers.
2. **Skip System Reserved Names**: Skip any function whose name starts with an underscore `_`.
3. **Skip Telemetry Library Functions**: Explicitly ignore your own runtime library functions (e.g. `update_runtime_eta`, `register_block`, etc.) and standard I/O library targets (`printf`, `fprintf`, `sprintf`).

**Code Filter Pattern**:
```cpp
for (Function &F : M) {
    if (F.isDeclaration()) continue;

    std::string name = F.getName().str();
    if (F.hasLinkOnceODRLinkage() || F.hasWeakLinkage() || F.hasAvailableExternallyLinkage()) {
        continue; // Skip standard lib inline templates
    }
    if (name.rfind("_", 0) == 0) {
        continue; // Skip compiler reserved internals
    }
    if (name == "printf" || name == "fprintf" || name == "update_runtime_eta") {
        continue; // Skip explicit runtime and telemetry
    }
    // Safe to analyze and instrument...
}
```

---

## 3. Host Analysis Manager Hanger Prevention

### The Problem
Querying host analysis passes (like `LoopAnalysis` or `DominatorTreeAnalysis`) via `FunctionAnalysisManager` inside a dynamic DLL plugin often hangs `clang.exe`. This occurs because the DLL contains its own copy of LLVM's static `AnalysisKey` variables. The key memory addresses mismatch between the host and the DLL, causing lookup failures that trigger infinite exception loops.

### The Solution
Implement control-flow graph (CFG) analysis locally in the pass. For loop detection, a simple local Depth-First Search (DFS) on the basic block graph is sufficient to find back-edges (and loop headers):
1. Track state per block: `0` (unvisited), `1` (visiting), `2` (visited).
2. Traversal: If you encounter a block currently in `1` (visiting) state, you have found a back-edge. Its target is a loop header.

**DFS Loop Header Finder**:
```cpp
void findLoopHeadersDFS(BasicBlock *BB, 
                        std::unordered_map<BasicBlock*, int> &state, 
                        std::unordered_set<BasicBlock*> &headers) {
    state[BB] = 1; // Visiting
    for (BasicBlock *Succ : successors(BB)) {
        if (state[Succ] == 1) {
            headers.insert(Succ); // Found back-edge!
        } else if (state[Succ] == 0) {
            findLoopHeadersDFS(Succ, state, headers);
        }
    }
    state[BB] = 2; // Visited
}
```

---

## 4. Debug Location (Line Number) Extraction

### The Problem
By default, BasicBlocks in LLVM do not carry meaningful human-readable names, making graph visualizations difficult to debug.

### The Solution
Iterate instructions in the BasicBlock to find the first valid `DebugLoc` metadata, and extract the source line number:
```cpp
unsigned Line = 0;
for (Instruction &I : BB) {
    const DebugLoc &DL = I.getDebugLoc();
    if (DL) {
        Line = DL.getLine();
        break;
    }
}
if (Line > 0) {
    // Append [L:Line] to the block name
}
```
*Note: Ensure the target program is compiled with `-g` debug symbols so the compiler emits this metadata.*

---

## 5. Loop Modulo Sampling Guidelines

- **Tight Computation Loops**: Use modulo sampling (e.g. `counter % 1000 == 0`) to avoid profiling overhead.
- **Slow/Event Loops**: For slow loops, event loops, or user-interactive cycles containing delays (`Sleep`), modulo sampling will delay updates for minutes. Disable modulo sampling (or set modulo to `1`) to allow immediate visits, tracking, and dynamic edge mapping.

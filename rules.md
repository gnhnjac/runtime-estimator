# Project Execution Rules

This document outlines important execution guidelines and constraints for developers and agentic assistants working on the Profile-Guided Runtime Estimator project.

## 1. Do Not Run Infinite Loops Synchronously

> [!WARNING]
> Do **NOT** run instrumented programs that loop infinitely (such as `build\test_loop.exe`) as synchronous terminal commands. Doing so will cause the execution step/task to hang and get stuck indefinitely.

- If you must run a loop-test or any long-running/infinite program, it must be launched asynchronously in the background as a task.
- Alternatively, limit the iteration counts of test binaries by passing a finite count parameter when supported (e.g., `build\test_simple.exe 1` or `build\test_math.exe 2000000`).
- Ensure any background tasks executing infinite loops are terminated (`killed`) using task management tools as soon as their verification telemetry has been gathered.

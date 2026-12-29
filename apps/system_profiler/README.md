# Classic System Profiler

Standalone clean-room reimplementation of Classic Mac OS 7.5.5 **Apple System Profiler** with 4 diagnostic tabs (**System Overview**, **Memory**, **Volumes**, **Extensions**), `Copy Report` & `.txt` export, and live `Gestalt` probing on real Classic Mac OS (PPC / 68k via Retro68).

## Build (Linux / Win64 MinGW-w64)
```bash
cmake -S apps/system_profiler -B build-system-profiler -DCMAKE_BUILD_TYPE=Release
cmake --build build-system-profiler -j
./build-system-profiler/system_profiler --demo-screenshot system_profiler.png
```

## Build (Native Classic Mac OS PPC / 68k)
Enable `-DSYSTEMPROFILER_REAL_MACOS=ON` with your Retro68 toolchain file (packages `resources/system_profiler.r`).

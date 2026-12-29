# Clean-Room Multiversal Stubs (`cmake/multiversal_stubs/`)

Zero-proprietary, MIT-licensed minimal Classic Mac OS 7.5.5–9.2.2 Toolbox stub
headers for compile-time verification of all `*_REAL_MACOS=1` entrypoints
(`browser/src/ppc_macos_main.cpp` and `apps/*/src/*_macos_main.cpp`) with
`powerpc-linux-gnu-g++` or `m68k-linux-gnu-g++` when a full Retro68 /
Multiversal Interfaces installation is not present.

Usage:
```bash
powerpc-linux-gnu-g++ -O3 -std=c++17 -Wall -Wextra -Wno-unused-parameter -Werror \
  -DMACWEB_REAL_MACOS=1 -Icmake/multiversal_stubs -Ibrowser/src -Isrc \
  -c browser/src/ppc_macos_main.cpp -o /dev/null
```

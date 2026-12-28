# Classic Disk First Aid

Standalone clean-room reimplementation of Classic Mac OS 7.5.5 **Disk First Aid** with genuine HFS (`0x4244`) / MFS (`0xD2D7`) Master Directory Block parsing, Volume Bitmap free-block auditing, B-Tree header node validation, and non-destructive repair.

## Build (Linux / Win64 MinGW-w64)
```bash
cmake -S apps/disk_first_aid -B build-disk-first-aid -DCMAKE_BUILD_TYPE=Release
cmake --build build-disk-first-aid -j
./build-disk-first-aid/disk_first_aid --demo-screenshot disk_first_aid.png
```

## Build (Native Classic Mac OS PPC / 68k)
Enable `-DDISKFIRSTAID_REAL_MACOS=ON` with your Retro68 toolchain file.

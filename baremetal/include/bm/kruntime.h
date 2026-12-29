#pragma once
#include <stddef.h>
#include <stdint.h>

namespace bm {

void kprintf(const char* fmt, ...);

void heapInit(uintptr_t startAddr, size_t totalBytes);
size_t heapUsedBytes();
size_t heapFreeBytes();
size_t heapTotalBytes();

void runGlobalCtors();

} // namespace bm

// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW: older OpenOrbis SDKs do not export the optional JIT shared-memory
// syscalls used by ps4-kit. Returning an error lets its runtime fall back to
// regular executable-memory strategies instead of leaving unresolved imports.
#include <cstddef>
#include <cstdint>

extern "C" int32_t pbox_sceKernelJitCreateSharedMemory(const char*, std::size_t, int32_t, int32_t*)
    __asm__("sceKernelJitCreateSharedMemory");
extern "C" int32_t pbox_sceKernelJitCreateSharedMemory(const char*, std::size_t, int32_t, int32_t*) {
    return -1;
}

extern "C" int32_t pbox_sceKernelJitCreateAliasOfSharedMemory(int32_t, int32_t, int32_t*)
    __asm__("sceKernelJitCreateAliasOfSharedMemory");
extern "C" int32_t pbox_sceKernelJitCreateAliasOfSharedMemory(int32_t, int32_t, int32_t*) {
    return -1;
}

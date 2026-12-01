#pragma once

#if defined(_WIN32)
// Declare the loader entry points directly: windows.h defines S_OK/HRESULT/
// ULONG globally, which collide with the shim's ABI constants and types.
extern "C" {
void *__stdcall GetModuleHandleA(const char *);
void *__stdcall LoadLibraryA(const char *);
using ProcAddress = void (__stdcall *)();
ProcAddress __stdcall GetProcAddress(void *, const char *);
int __stdcall FreeLibrary(void *);
}
#else
#include <dlfcn.h>
#endif

namespace ovtest {

// Tests execute static ov_core, so a module lookup only proves an export
// exists: never call through the returned module on Windows.
inline bool hasExport(const char *name) {
#if defined(_WIN32)
  // MSVC emits openvoodoo.dll; MinGW emits libopenvoodoo.dll.
  for (const char *dll : {"openvoodoo.dll", "libopenvoodoo.dll"}) {
    void *module = GetModuleHandleA(dll);
    bool loaded = false;
    if (!module) {
      module = LoadLibraryA(dll);
      loaded = true;
    }
    const bool found = module && GetProcAddress(module, name) != nullptr;
    if (loaded && module)
      FreeLibrary(module);
    if (found)
      return true;
  }
  return false;
#else
  // Tests execute static ov_core; look up the shared library for export checks.
  void *module = dlopen("./libopenvoodoo.so", RTLD_NOW | RTLD_LOCAL);
  const bool found = module ? dlsym(module, name) != nullptr
                            : dlsym(RTLD_DEFAULT, name) != nullptr;
  if (module)
    dlclose(module);
  return found;
#endif
}

} // namespace ovtest

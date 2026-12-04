#pragma once
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#ifndef EIDOS_BENCH_REVISION
#define EIDOS_BENCH_REVISION "unknown"
#endif
#ifndef EIDOS_BENCH_RUST
#define EIDOS_BENCH_RUST "unknown"
#endif
#ifndef EIDOS_BENCH_DIRTY
#define EIDOS_BENCH_DIRTY 1
#endif
#define EIDOS_NATIVE_VIEW_SCOPE                                                \
  "managed root, list viewport, row holders, padded columns, labels; "         \
  "excludes toolkit-owned scroll document/chrome and outer window/EidosRoot"
static void environment() {
  USHORT process_machine = 0, native_machine = 0;
  IsWow64Process2(GetCurrentProcess(), &process_machine, &native_machine);
  const char *native_arch = native_machine == IMAGE_FILE_MACHINE_ARM64 ? "arm64"
                            : native_machine == IMAGE_FILE_MACHINE_AMD64
                                ? "x86_64"
                                : "other";
  const char *context = std::getenv("EIDOS_BENCH_VM_CONTEXT");
  OSVERSIONINFOW version{};
  version.dwOSVersionInfoSize = sizeof(version);
  using Version = LONG(WINAPI *)(OSVERSIONINFOW *);
  auto query =
      (Version)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
  if (query)
    query(&version);
  char machine[MAX_COMPUTERNAME_LENGTH + 1];
  DWORD length = sizeof(machine);
  GetComputerNameA(machine, &length);
  printf("\"environment\":{\"machine\":\"%s\",\"os\":\"Windows %lu.%lu build "
         "%lu\",\"architecture\":\"x86_64\",\"guest_native_architecture\":\"%"
         "s\",\"execution_mode\":\"%s\",\"machine_context\":\"%s\",\"toolkit\":"
         "\"Win32 "
         "GDI+\",\"scale\":%.3f,\"bitmap_scale\":1,\"build_mode\":\"release\","
         "\"compiler\":\"MSVC "
         "%d\",\"rust_compiler\":\"%s\",\"native_view_scope\":\"%s\","
         "\"revision\":\"%s\",\"dirty\":%s},",
         machine, version.dwMajorVersion, version.dwMinorVersion,
         version.dwBuildNumber, native_arch,
         (process_machine || native_machine == IMAGE_FILE_MACHINE_ARM64)
             ? "emulated"
             : "native",
         context ? context : "unreported", GetDpiForSystem() / 96.,
         _MSC_FULL_VER, EIDOS_BENCH_RUST, EIDOS_NATIVE_VIEW_SCOPE,
         EIDOS_BENCH_REVISION, EIDOS_BENCH_DIRTY ? "true" : "false");
}

#pragma once
#include <windows.h>
#include <intrin.h>
#include <thread>
#include <cassert>
#include <cstdio>

// Fixture-only wall-clock bound; it also fires when the UI stops pumping.
struct OwnedFixtureWatchdog {
  [[noreturn]] static void fail(UINT status) noexcept {
    // A hung fixture may hold CRT or loader locks. Skip I/O and DLL teardown.
    TerminateProcess(GetCurrentProcess(), status ? status : 1);
    __fastfail(FAST_FAIL_FATAL_APP_EXIT);
  }

  HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread worker;
  OwnedFixtureWatchdog() {
    if (!stop)
      fail(125);
    try {
      worker = std::thread([event = stop] {
        DWORD result = WaitForSingleObject(event, 15000);
        if (result == WAIT_TIMEOUT)
          fail(124);
        if (result != WAIT_OBJECT_0)
          fail(125);
      });
    } catch (...) {
      fail(125);
    }
  }
  ~OwnedFixtureWatchdog() {
    if (!SetEvent(stop))
      fail(125);
    try {
      worker.join();
    } catch (...) {
      fail(125);
    }
    if (!CloseHandle(stop))
      fail(125);
  }
};

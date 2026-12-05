#pragma once
#include <thread>
#include <cassert>
#include <cstdio>
// Fixture-only wall-clock bound; it also fires when the UI stops pumping.
struct OwnedFixtureWatchdog {
  HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread worker;
  OwnedFixtureWatchdog() {
    assert(stop);
    worker = std::thread([event = stop] {
      if (WaitForSingleObject(event, 15000) == WAIT_TIMEOUT) {
        fputs("TIMEOUT: owned native fixture exceeded 15 seconds\n", stderr);
        fflush(stderr);
        // Process termination releases this fixture's windows and modal loops.
        ExitProcess(124);
      }
    });
  }
  ~OwnedFixtureWatchdog() { SetEvent(stop); worker.join(); CloseHandle(stop); }
};

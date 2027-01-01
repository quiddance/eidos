"""Run the watchdog against a fake Win32 wait API without starting WinUI."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
STUB = r"""
#include <atomic>
#include <cstdlib>
#include <string_view>
#include <thread>
using HANDLE = void *;
using DWORD = unsigned;
using UINT = unsigned;
constexpr DWORD WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258;
constexpr int TRUE = 1, FALSE = 0, FAST_FAIL_FATAL_APP_EXIT = 7;
std::string_view mode;
std::atomic<bool> stopped{false};
int process, event;
HANDLE GetCurrentProcess() { return &process; }
HANDLE CreateEventW(void *, int, int, void *) {
  return mode == "create" ? nullptr : &event;
}
DWORD WaitForSingleObject(HANDLE h, DWORD ms) {
  if (h != &event || ms != 15000) std::_Exit(99);
  if (mode == "timeout") return WAIT_TIMEOUT;
  if (mode == "wait") return ~0u;
  while (!stopped.load()) std::this_thread::yield();
  return WAIT_OBJECT_0;
}
bool SetEvent(HANDLE h) {
  if (h != &event || mode == "signal") return false;
  stopped = true;
  return true;
}
bool CloseHandle(HANDLE h) { return h == &event && stopped && mode != "close"; }
bool TerminateProcess(HANDLE h, UINT code) {
  if (h != &process) std::_Exit(99);
  if (mode == "fallback") return false;
  std::_Exit(code);
}
[[noreturn]] void __fastfail(unsigned code) { std::_Exit(code == FAST_FAIL_FATAL_APP_EXIT ? 126 : 99); }
"""
CLIENT = r"""
#include "windows-fixture-watchdog.h"
int main(int, char **argv) {
  mode = argv[1];
  if (mode == "guard") OwnedFixtureWatchdog::fail(23);
  if (mode == "zero" || mode == "fallback") OwnedFixtureWatchdog::fail(0);
  OwnedFixtureWatchdog watchdog;
}
"""


def main():
    with tempfile.TemporaryDirectory() as directory:
        folder = Path(directory)
        (folder / 'windows.h').write_text(STUB)
        (folder / 'intrin.h').write_text('')
        source = folder / 'check.cpp'
        source.write_text(CLIENT)
        check = folder / 'check'
        subprocess.run(['c++', '-std=c++20', '-DNDEBUG', '-pthread', '-I', folder,
                        '-I', HERE, source, '-o', check], check=True)
        cases = dict(clean=0, guard=23, zero=1, timeout=124, create=125,
                     wait=125, signal=125, close=125, fallback=126)
        for mode, expected in cases.items():
            result = subprocess.run([check, mode], capture_output=True, timeout=3)
            if result.returncode != expected or result.stdout or result.stderr:
                raise SystemExit(f'{mode}: unexpected result {result}')
        print(f'{len(cases)} watchdog cases passed')


if __name__ == '__main__':
    main()

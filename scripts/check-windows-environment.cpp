#include "environment.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
static unsigned deliveries, wakes;
static std::array<uint8_t, 12> received{};
static std::shared_ptr<eidos_environment::Wake> reentrant;
extern "C" int32_t eidos_ui_environment(EidosUi *, EidosBytes bytes) {
  assert(bytes.len == 12);
  std::copy(bytes.data, bytes.data + 12, received.begin());
  deliveries++;
  if (reentrant) {
    auto state = std::move(reentrant);
    state->mark();
  }
  return 1;
}
static LRESULT CALLBACK owner(HWND window, UINT message, WPARAM wparam,
                              LPARAM lparam) {
  if (message == WM_APP + 2) {
    if (wparam == 77)
      wakes++;
    return 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
int main() {
  WNDCLASSW type{};
  type.lpfnWndProc = owner;
  type.hInstance = GetModuleHandleW(nullptr);
  type.lpszClassName = L"EidosEnvironmentPeer";
  assert(RegisterClassW(&type));
  HWND window = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 1, 1,
                                HWND_MESSAGE, nullptr, type.hInstance, nullptr);
  assert(window);
  eidos_environment::Observation observation(window, 77);
  assert(observation.settings && observation.colors &&
         observation.colorAttached);
  auto actual = observation.read();
  assert(actual[0] == 1 && actual[4] >= 1 && actual[4] <= 2 && actual[8] >= 1 &&
         actual[8] <= 2);
  reentrant = observation.wake;
  assert(observation.deliver(reinterpret_cast<EidosUi *>(1)));
  assert(received == actual && deliveries == 1 && observation.wake->dirty);
  assert(observation.deliver(reinterpret_cast<EidosUi *>(1)) &&
         deliveries == 1);
  MSG message;
  while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
    DispatchMessageW(&message);
  wakes = 0;
  for (unsigned i = 0; i < 20; i++)
    observation.wake->mark();
  while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
    DispatchMessageW(&message);
  assert(wakes == 1);
  assert(observation.deliver(reinterpret_cast<EidosUi *>(1)) &&
         deliveries == 1);
  auto late = observation.wake;
  observation.close();
  late->mark();
  while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
    DispatchMessageW(&message);
  assert(wakes == 1 && late->closed);
  PostMessageW(window, WM_APP + 2, 78, 0);
  while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
    DispatchMessageW(&message);
  assert(wakes == 1);
  DestroyWindow(window);
  UnregisterClassW(type.lpszClassName, type.hInstance);
  puts("PASS Windows environment: actual UISettings read/events, coalesced "
       "owner wake, reentrant notification, late callback close");
  return 0;
}

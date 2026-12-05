// Native adapter peer: fixture registry only, no clipboard writes or URL launches.
#define NOMINMAX
#include <windows.h>
#include "eidos_ui.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>
static uint32_t receivedId = 0, receivedStatus = 0;
static std::string received;
static std::string identifier;
extern "C" EidosBytes eidos_ui_identifier(EidosUi *) {
  return {reinterpret_cast<const uint8_t *>(identifier.data()), identifier.size()};
}
extern "C" int32_t eidos_ui_service_result(EidosUi *, uint32_t id, uint32_t status, EidosBytes result) {
  receivedId = id; receivedStatus = status;
  received.assign(result.len ? reinterpret_cast<const char *>(result.data) : "", result.len);
  return 1;
}
static std::wstring wide(EidosBytes value) {
  return std::wstring(reinterpret_cast<const char *>(value.data),
                      reinterpret_cast<const char *>(value.data) + value.len);
}
static void check(EidosUi *, int ok) { assert(ok); }
#include "system_services.h"
static EidosBytes bytes(const char *value) {
  return {reinterpret_cast<const uint8_t *>(value), strlen(value)};
}
static void submit(EidosServices &s, uint32_t id, uint32_t kind, const char *text, const char *value) {
  EidosCommand c{};
  c.op = EIDOS_SERVICE_REQUEST; c.id = id; c.kind = kind;
  c.text = bytes(text); c.label = bytes(value);
  s.capture(c);
}
static void expect(EidosServices &s, uint32_t id, uint32_t status, const char *value) {
  ULONGLONG end = GetTickCount64() + 5000;
  while (receivedId != id && GetTickCount64() < end) {
    s.drain(reinterpret_cast<EidosUi *>(1));
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message); DispatchMessageW(&message);
    }
    Sleep(1);
  }
  assert(receivedId == id && receivedStatus == status);
  if (value) assert(received == value);
}
int main() {
  HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  assert(SUCCEEDED(apartment));
  identifier = "dev.eidos.servicecheck.p" + std::to_string(GetCurrentProcessId()) +
               ".t" + std::to_string(GetTickCount64());
  HWND window = CreateWindowExW(0, L"STATIC", L"Eidos service peer", 0, 0, 0, 1, 1,
                                HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(window);
  auto services = std::make_shared<EidosServices>(reinterpret_cast<EidosUi *>(1), window, 1);
  auto &s = *services;
  submit(s, 1, 0, "", ""); expect(s, 1, 0, nullptr);
  assert(received.size() == 8 && (unsigned char)received[0] == 254 && received[1] == 7);
  submit(s, 2, 4, "Case", ""); expect(s, 2, 1, "");
  submit(s, 3, 5, "Case", "UTF-8: \xc3\xa9"); expect(s, 3, 0, "");
  submit(s, 4, 4, "Case", ""); expect(s, 4, 0, "UTF-8: \xc3\xa9");
  submit(s, 5, 4, "case", ""); expect(s, 5, 1, "");
  submit(s, 6, 5, "../invalid", "x"); expect(s, 6, 6, nullptr);
  submit(s, 7, 3, "relative/path", ""); expect(s, 7, 6, nullptr);
  submit(s, 8, 5, "cancelled", "must not persist");
  EidosCommand cancel{}; cancel.op = EIDOS_SERVICE_CANCEL; cancel.id = 8;
  s.capture(cancel);
  submit(s, 9, 4, "cancelled", ""); expect(s, 9, 1, "");
  submit(s, 10, 6, "Case", ""); expect(s, 10, 0, "");
  submit(s, 11, 6, "Case", ""); expect(s, 11, 0, "");
  HKEY malformed = nullptr;
  assert(RegOpenKeyExW(HKEY_CURRENT_USER, s.registryPath.c_str(), 0, KEY_SET_VALUE, &malformed) == ERROR_SUCCESS);
  const BYTE invalid[] = {1, 2, 3};
  assert(RegSetValueExW(malformed, L"62726f6b656e", 0, REG_BINARY, invalid, sizeof(invalid)) == ERROR_SUCCESS);
  RegCloseKey(malformed);
  submit(s, 12, 4, "broken", ""); expect(s, 12, 7, nullptr);
  submit(s, 13, 6, "broken", ""); expect(s, 13, 0, "");
  submit(s, 14, 5, "closed", "must not persist");
  std::wstring registryPath = s.registryPath;
  s.close();
  assert(receivedId == 13);
  std::weak_ptr<EidosServices> retired = services;
  services.reset();
  ULONGLONG retirementEnd = GetTickCount64() + 5000;
  while (!retired.expired() && GetTickCount64() < retirementEnd) Sleep(1);
  assert(retired.expired());
  assert(RegDeleteKeyW(HKEY_CURRENT_USER, registryPath.c_str()) == ERROR_SUCCESS);
  auto parent = registryPath.substr(0, registryPath.rfind(L'\\'));
  assert(RegDeleteKeyW(HKEY_CURRENT_USER, parent.c_str()) == ERROR_SUCCESS);
  DestroyWindow(window);
  CoUninitialize();
  puts("PASS native Windows services: capabilities, preferences, validation, cancellation, close");
  return 0;
}

#define main previousServiceChecks
#include "check-windows-services.cpp"
#undef main
int main() {
  assert(previousServiceChecks() == 0);
  wchar_t directory[MAX_PATH]{}, path[MAX_PATH]{};
  assert(GetTempPathW(MAX_PATH, directory) && GetTempFileNameW(directory, L"eid", 0, path));
  HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  assert(file != INVALID_HANDLE_VALUE);
  const uint8_t original[] = {0, 255, 2, 3}; DWORD count = 0;
  assert(WriteFile(file, original, sizeof(original), &count, nullptr) && count == sizeof(original));
  assert(CloseHandle(file));
  EidosServices services(reinterpret_cast<EidosUi *>(1), nullptr, 0);
  EidosServices::Request read{};
  assert(read.prepare_file());
  read.kind = EIDOS_SERVICE_OPEN_FILE; read.file_path = path;
  read.file_name = "sample.bin"; read.maximum = sizeof(original);
  services.file_io(read);
  assert(read.status == EIDOS_SERVICE_OK && read.output.size() == 4 + 10 + sizeof(original));
  assert(!memcmp(read.output.data() + 14, original, sizeof(original)));
  read.maximum = sizeof(original) - 1; read.status = 0; read.output.clear();
  services.file_io(read); assert(read.status == EIDOS_SERVICE_FAILED);
  EidosServices::Request write{};
  assert(write.prepare_file());
  write.replace_existing = true;
  write.kind = EIDOS_SERVICE_EXPORT_FILE; write.file_path = path; write.file_bytes = {9, 0, 8};
  services.file_io(write); assert(write.status == EIDOS_SERVICE_OK);
  read.maximum = 4; read.status = 0; read.output.clear(); services.file_io(read);
  assert(read.status == 0 && read.output.size() == 17 && !memcmp(read.output.data() + 14, write.file_bytes.data(), 3));
  // A destination created after a new-file choice must remain intact.
  write.replace_existing = false; write.file_bytes = {1}; services.file_io(write);
  assert(write.status == EIDOS_SERVICE_FAILED);
  read.output.clear(); services.file_io(read);
  assert(read.output.size() == 17 && read.output[14] == 9 && read.output[16] == 8);
  write.replace_existing = true; write.cancel(); services.file_io(write);
  read.output.clear(); services.file_io(read); assert(read.output.size() == 17);
  // A pending native read retires after cancellation without waiting on the UI.
  GUID identifier{}; wchar_t unique[40]{};
  assert(SUCCEEDED(CoCreateGuid(&identifier)) && StringFromGUID2(identifier, unique, 40));
  std::wstring pipeName = L"\\\\.\\pipe\\eidos-file-check-" + std::wstring(unique);
  HANDLE pipe = CreateNamedPipeW(pipeName.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
      PIPE_TYPE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr);
  assert(pipe != INVALID_HANDLE_VALUE);
  HANDLE writer = CreateFileW(pipeName.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  assert(writer != INVALID_HANDLE_VALUE);
  EidosServices::Request blocked{}; assert(blocked.prepare_file());
  std::atomic<bool> entered{false}; bool transferred = true; DWORD transferError = 0;
  std::thread reader([&] {
    char byte; DWORD received = 0; entered = true;
    transferred = fileTransfer(blocked, pipe, false, &byte, 1, 0, received);
    transferError = GetLastError();
  });
  while (!entered) std::this_thread::yield();
  blocked.cancel(); reader.join();
  assert(!transferred && transferError == ERROR_OPERATION_ABORTED);
  CloseHandle(writer); CloseHandle(pipe);
  for (const auto *name : {L"CON.txt", L"LPT1", L"COM\u00b9", L"bad:name", L"name.", L"name ", L".."})
    assert(!portableFileName(name));
  EidosServices::Request decoded{}; decoded.kind = EIDOS_SERVICE_OPEN_FILE;
  const uint8_t invalid[] = {0, 0, 0, 0};
  assert(!EidosServices::file_decode(decoded, {invalid, sizeof(invalid)}));
  assert(!EidosServices::file_decode(decoded, {nullptr, eidosFileLimit + 260}));
  assert(DeleteFileW(path));
  puts("PASS Windows file wire and IO: binary snapshot, byte bound, atomic export, cancelled write, portable names");
}

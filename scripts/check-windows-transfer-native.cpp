#define EIDOS_EXTERNAL_HOST
#include "main.cpp"
#include "windows-fixture-watchdog.h"
#include "windows-transfer-fixture.h"
#include <cassert>
#include <cstdio>
int main() {
  OwnedFixtureWatchdog watchdog;
  assert(SUCCEEDED(OleInitialize(nullptr)));
  using namespace eidos_transfers;
  assert(basename((const uint8_t *)"file_name.txt", 13, true));
  assert(!basename((const uint8_t *)"CON.txt", 7, true));
  assert(!basename((const uint8_t *)"../x", 4, false));
  auto budget = std::make_shared<Budget>();
  auto source = std::make_shared<Source>();
  source->kind = 2;
  source->reservation = std::make_shared<Reservation>(budget, 3, false);
  source->body = {'a', 0, 'b'};
  source->files.push_back({L"owned.txt", 0, 3});
  ComPtr<IDataObject> object;
  object.Attach(new DataObject(source));
  FORMATETC format{DataObject::contents(), nullptr, DVASPECT_CONTENT, 0,
                   TYMED_ISTREAM};
  Medium data;
  assert(SUCCEEDED(object->GetData(&format, &data.value)));
  Load malformed;
  malformed.maximum = 16;
  malformed.maxFiles = 1;
  std::vector<uint8_t> partial;
  assert(!Coordinator::readStream(nullptr, malformed, 16, partial) &&
         malformed.error == 6);
  ComPtr<FixtureTransferObject> malformedObject;
  malformedObject.Attach(new FixtureTransferObject(object.Get()));
  malformedObject->null_stream = true;
  Load nativeFailure;
  nativeFailure.kind = 2;
  nativeFailure.maxFiles = 1;
  nativeFailure.maximum = 16;
  Coordinator::intake(nativeFailure, malformedObject.Get());
  assert(nativeFailure.error == 6);
  malformedObject.Reset();
  source->live = false;
  source.reset();
  object.Reset();
  char bytes[4]{};
  ULONG count = 0;
  assert(data.value.pstm->Read(bytes, 4, &count) == S_FALSE && count == 3 &&
         bytes[0] == 'a' && bytes[1] == 0 && bytes[2] == 'b');
  LARGE_INTEGER zero{};
  assert(SUCCEEDED(data.value.pstm->Seek(zero, STREAM_SEEK_SET, nullptr)));
  ComPtr<IStream> clone;
  assert(SUCCEEDED(data.value.pstm->Clone(&clone)));
  assert(clone->Read(bytes, 3, &count) == S_OK && count == 3);
  clone.Reset();
  ReleaseStgMedium(&data.value);
  data.value = {};
  assert(budget->bytes == 0);
  bool busy = false;
  auto hold = std::make_shared<Reservation>(budget, budgetLimit, false);
  try {
    Reservation rejected(budget, 1, false);
  } catch (...) {
    busy = true;
  }
  assert(busy);
  hold.reset();
  puts("PASS Windows transfer native: immutable virtual-file reader ownership, "
       "portable names and retained-byte bound");
  OleUninitialize();
  return 0;
}

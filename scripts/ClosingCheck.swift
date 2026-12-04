import Foundation
@_silgen_name("eidos_test_cleanup_count") func cleanupCount() -> UInt
@_silgen_name("eidos_test_cancelled_count") func cancelledCount() -> UInt
@MainActor func closingCheck(_ host: EidosHost) async {
  let before = cleanupCount()
  let error = host.close()
  precondition(error?.contains("application callback panicked") == true)
  precondition(host.closed && host.views.isEmpty && cleanupCount() == before + 1)
  precondition(host.close() == nil)
  host.invalidate()
  for _ in 0..<50 {
    if cancelledCount() > 0 { break }
    try? await Task.sleep(nanoseconds: 10_000_000)
  }
  precondition(cancelledCount() > 0)
  print("PASS: closing failure cleaned native host and cancelled worker")
  exit(0)
}

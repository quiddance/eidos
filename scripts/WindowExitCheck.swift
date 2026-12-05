import AppKit
import Foundation

@MainActor func windowExitCheck(_ host:EidosHost) async throws {
  func marker(_ text:String){FileHandle.standardError.write(Data("WINDOW EXIT \(text)\n".utf8))}
  func settle() async throws{try await Task.sleep(nanoseconds:40_000_000)}
  func click(_ host:EidosHost,_ title:String){guard let button=host.views.values.compactMap({$0 as? NSButton}).first(where:{$0.title==title}) else{throwFailure("Missing \(title)")};button.performClick(nil)}
  func throwFailure(_ message:String)->Never{marker("FAIL \(message)");exit(1)}
  guard let index=CommandLine.arguments.firstIndex(of:"--observer-ready"),index+1<CommandLine.arguments.count else{throwFailure("Missing owned observer handshake")}
  let ready=CommandLine.arguments[index+1]
  marker("waiting for observer pid=\(ProcessInfo.processInfo.processIdentifier)")
  let deadline=ProcessInfo.processInfo.systemUptime+8
  while !FileManager.default.fileExists(atPath:ready)&&ProcessInfo.processInfo.systemUptime<deadline{try await settle()}
  guard FileManager.default.fileExists(atPath:ready) else{throwFailure("Exit observer not installed")}
  while (!NSApp.isActive || host.root.window?.isKeyWindow != true)&&ProcessInfo.processInfo.systemUptime<deadline{try await settle()}
  guard NSApp.isActive,host.root.window?.isKeyWindow == true else{throwFailure("Normal activation unavailable")}
  click(host,"Open child and close this window")
  var child:EidosHost?
  for _ in 0..<100{try await settle();child=NSApp.windows.compactMap{($0 as? EidosChildWindow)?.host}.first;if child != nil{break}}
  guard host.closed,let child,!child.closed else{throwFailure("Accepted child failed to outlive last opener")}
  marker("child survived opener")
  marker("final close requested")
  click(child,"Close this window")
  // Production NSApplication termination must end this process, not fixture exit(0).
  try await Task.sleep(nanoseconds:5_000_000_000)
  throwFailure("Final native window close did not terminate application")
}

// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "EidosCanvas",
    platforms: [.macOS(.v13), .iOS(.v16)],
    products: [.library(name: "EidosCanvas", targets: ["EidosCanvas"])],
    targets: [
        .target(name: "EidosCanvas"),
        .testTarget(name: "EidosCanvasTests", dependencies: ["EidosCanvas"]),
    ]
)

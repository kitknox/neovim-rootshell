// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "neovim-rootshell",
    platforms: [.iOS("18.0")],
    products: [.library(name: "nvim", targets: ["nvim", "NeovimRuntime"])],
    targets: [
        .target(
            name: "NeovimRuntime",
            resources: [.copy("NvimRuntime")]
        ),
        .binaryTarget(
            name: "nvim",
            url: "https://github.com/kitknox/neovim-rootshell/releases/download/v0.1.0/nvim.xcframework.zip",
            checksum: "b277f815536ef2bfe274d46720ebb7d9e244d01271564e5ee8404ec84383096c"
        )
    ]
)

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
            url: "https://github.com/kitknox/neovim-rootshell/releases/download/v0.1.2/nvim.xcframework.zip",
            checksum: "019960e6f80b23bcb9c0159aba4eb664be2cd50e9f18f637c822be7d50646042"
        )
    ]
)

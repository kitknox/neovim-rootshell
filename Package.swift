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
            url: "https://github.com/kitknox/neovim-rootshell/releases/download/v0.1.1/nvim.xcframework.zip",
            checksum: "60ab56650dceaae9e690b6bd0b472d4e834369ecdf6677de3b7aadd8bcfc80b5"
        )
    ]
)

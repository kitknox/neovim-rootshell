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
            url: "https://github.com/kitknox/neovim-rootshell/releases/download/v0.1.3/nvim.xcframework.zip",
            checksum: "3a7843bf38719ce475d3ae7e1911a50aeb040829fbf223a80814a4a585ae3aec"
        )
    ]
)

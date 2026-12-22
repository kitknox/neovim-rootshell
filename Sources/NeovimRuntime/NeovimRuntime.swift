import Foundation

public enum NeovimRuntime {
    /// The complete runtime tree for VIMRUNTIME, including plugins and queries.
    public static let url = Bundle.module.url(forResource: "NvimRuntime", withExtension: nil)
}

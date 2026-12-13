namespace OpgaRecomp.Setup.Windows;

/// <summary>
/// Names of the installed/staged layout. Not cosmetic: payload and toolkit identities hash relative paths that begin
/// with these strings, so changing one (including casing) invalidates every shipped fingerprint. Build-Installer.ps1
/// stages the payload with exactly these names.
/// </summary>
internal static class InstalledLayout
{
    public const string ToolkitDirectoryName = "Toolkit";
    public const string WorkspaceDirectoryName = "BuildWorkspace";

    /// <summary>
    /// The compiled game. Lower case on purpose; it is not part of any toolkit identity, so the name only has to agree
    /// with <see cref="LegacyGameDirectoryName"/> migration.
    /// </summary>
    public const string GameDirectoryName = "game";

    /// <summary>The extracted disc, below <see cref="GameDirectoryName"/>; holds <c>DATA\sys</c> and <c>DATA\files</c>.</summary>
    public const string GameAssetsDirectoryName = "assets";

    /// <summary>Layout of 0.9.x and earlier: <c>Game\</c> and <c>GameAssets\</c> side by side in the install root.</summary>
    public const string LegacyGameDirectoryName = "Game";
    public const string LegacyGameAssetsDirectoryName = "GameAssets";

    public const string InstallStateFileName = "install-state.json";
    public const string PayloadManifestFileName = "payload-manifest.json";

    /// <summary>The one translation project, below the build workspace.</summary>
    public const string ProjectRelativePath = @"projects\opga\recomp.yml";

    /// <summary>The aurora source tree, below the build workspace (the repository keeps it in third_party/aurora).</summary>
    public const string AuroraRelativePath = @"third_party\aurora";

    /// <summary>Payload entry names use forward slashes; the archive is written by tar.</summary>
    public const string ToolkitEntryPrefix = ToolkitDirectoryName + "/";
    public const string WorkspaceEntryPrefix = WorkspaceDirectoryName + "/";

    public static string Toolkit(string root) => Path.Combine(root, ToolkitDirectoryName);
    public static string Workspace(string root) => Path.Combine(root, WorkspaceDirectoryName);
    public static string Game(string root) => Path.Combine(root, GameDirectoryName);
    public static string GameAssets(string root) => Path.Combine(root, GameDirectoryName, GameAssetsDirectoryName);

    /// <summary>The extracted disc's <c>DATA</c> directory: the runtime's <c>dvd_root</c>.</summary>
    public static string GameData(string root) => Path.Combine(GameAssets(root), "DATA");

    public static string LegacyGameAssets(string root) => Path.Combine(root, LegacyGameAssetsDirectoryName);
    public static string LegacyGameData(string root) => Path.Combine(LegacyGameAssets(root), "DATA");

    /// <summary>
    /// The pinned offline dependency sources shipped under <c>BuildWorkspace\Dependencies</c>. This is the one list:
    /// Build-Installer.ps1 stages exactly these directories and launcher/Test-PinnedFacts.ps1 fails the release build
    /// if its copy and this one disagree.
    /// </summary>
    public static readonly string[] DependencyNames =
    [
        "abseil-cpp", "dawn_prebuilt", "fmt", "freetype", "imgui", "libusb", "native_prebuilt",
        "png", "SDL", "sqlite3", "tracy", "xxhash", "zlib", "zstd"
    ];
}

/// <summary>
/// Source-owned files copied verbatim beside the game. One inventory drives identity
/// (<see cref="ToolkitFingerprint.ComputeRuntimeAssets"/>), verification, and publication. Renaming an identity key
/// below requires bumping the fingerprint's version salt.
/// </summary>
internal static class ProductRuntimeAssets
{
    /// <summary>
    /// Single files, given as their path below <c>runtime/assets</c> and their path below the product directory.
    /// </summary>
    public static readonly (string[] SourceRelativePath, string ProductFileName)[] Files =
    [
        (["dsp", "dsp_coef.bin"], "dsp_coef.bin"),
        .. KeyboardPrompt("replace", "tex1_16x16_44c2ae5c4cb38107_5.png"),
        .. KeyboardPrompt("replace", "tex1_16x16_bc4961957bd7439c_5.png"),
        .. KeyboardPrompt("replace", "tex1_16x16_fd81aff1b5b73fb1_5.png"),
        .. KeyboardPrompt("replace", "tex1_24x24_45d73a530136423a_0fb003bf81a12e7a_8.png"),
        .. KeyboardPrompt("replace", "tex1_24x24_6ef5c13d0d352905_4f36bde5d6bd0544_8.png"),
        .. KeyboardPrompt("replace", "tex1_24x24_78eaf880e8168fc8_de58e716380c0dbf_8.png"),
        .. KeyboardPrompt("replace", "tex1_24x24_7b7e39d2282804af_100702b8978ddb9e_8.png"),
        .. KeyboardPrompt("replace", "tex1_24x24_cf365e4e2b7f631b_2cd828ece160ef47_8.png"),
        .. KeyboardPrompt("replace", "tex1_24x24_e6969393b7c68547_600f9afdbf844c7f_8.png"),
        .. KeyboardPrompt("patch", "tex1_128x32_1c33faafefc01de2_5.png"),
        .. KeyboardPrompt("patch", "tex1_128x64_419385cc4f22437a_5.png"),
        .. KeyboardPrompt("patch", "tex1_128x64_fe35438c2f0b69c3_5.png")
    ];

    /// <summary>
    /// The keyboard / mouse button prompts (runtime/src/keyboard_prompts.cpp), kept under the same
    /// <c>keyboard_prompts/&lt;kind&gt;/</c> folders beside the game as in the source tree. The list must name every
    /// file there: <see cref="ToolkitFingerprint.ComputeRuntimeAssets"/> refuses a folder that holds a file it does
    /// not, so a set regenerated by programs/ButtonPrompts/gen.cs cannot ship half-listed.
    /// </summary>
    public const string KeyboardPromptsDirectory = "keyboard_prompts";

    private static (string[], string)[] KeyboardPrompt(string kind, string fileName) =>
        [([KeyboardPromptsDirectory, kind, fileName], $"{KeyboardPromptsDirectory}/{kind}/{fileName}")];

    public static string SourceFile(string sourceAssets, string[] relativePath) =>
        Path.Combine([sourceAssets, .. relativePath]);
}

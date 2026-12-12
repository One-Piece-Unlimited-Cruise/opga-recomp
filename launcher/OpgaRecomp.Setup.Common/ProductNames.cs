namespace OpgaRecomp.Setup.Common;

/// <summary>
/// The names every setup host, script, and the runtime agree on. The file-system name is the runtime's
/// <c>kApplicationDirectoryName</c> (runtime/include/runtime_config.h): it names the per-user data directory,
/// so the two must never drift apart.
/// </summary>
public static class ProductNames
{
    public const string DisplayName = "One Piece: Recompiled Grand Adventure";
    public const string FileSystemName = "One Piece Recompiled Grand Adventure";

    public const string TechnicalId = "opga-recomp";

    /// <summary>The translated game executable without extension (CMake target <c>opga_recomp</c>).</summary>
    public const string GameExecutableBaseName = "opga-recomp";

    public const string SetupBaseName = "opga-recomp-setup";

    /// <summary>The only supported disc: One Piece Grand Adventure, NTSC-U.</summary>
    public const string GameId = "GOQEAF";
    public const string GameTitle = "One Piece Grand Adventure";

    public static string GameExecutableFileName =>
        OperatingSystem.IsWindows() ? GameExecutableBaseName + ".exe" : GameExecutableBaseName;
}

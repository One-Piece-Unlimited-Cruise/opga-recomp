using OpgaRecomp.Setup.Common;

namespace OpgaRecomp.Setup.Windows;

/// <summary>
/// Where the game's saves live. The game saves through the GameCube CARD library onto aurora's memory card emulation:
/// a GCI folder per slot below the runtime's user-data directory (the directory that holds Config.toml), named after
/// the disc region (runtime/include/hle/card_bridge.h; aurora <c>get_card_full_path</c>: the fourth game-id character,
/// E = USA, P = EUR, J = JAP). For GOQEAF that is <c>&lt;user data&gt;\USA\Card A</c>. Setup never creates, writes or
/// deletes these folders: they hold the user's saves.
/// </summary>
internal static class MemoryCardFolder
{
    public const string SlotADirectoryName = "Card A";
    public const string SlotBDirectoryName = "Card B";

    /// <summary>The region directory aurora puts both slots in, from <see cref="ProductNames.GameId"/>.</summary>
    public static string RegionDirectoryName => RegionDirectoryNameFor(ProductNames.GameId);

    internal static string RegionDirectoryNameFor(string gameId) =>
        gameId.Length < 4
            ? throw new ArgumentException($"'{gameId}' is not a game id.", nameof(gameId))
            : gameId[3] switch
            {
                'P' => "EUR",
                'J' => "JAP",
                _ => "USA",
            };

    /// <summary>The runtime's user-data directory for an installation (portable <c>UserData</c> or per-user data).</summary>
    public static string UserDataDirectory(string? installDirectory) =>
        RuntimeConfiguration.ConfigDirectory(RuntimeConfiguration.ResolveConfigPath(installDirectory));

    /// <summary>The directory holding both memory card slots of an installation: the user's saves.</summary>
    public static string SavesDirectory(string? installDirectory) =>
        Path.Combine(UserDataDirectory(installDirectory), RegionDirectoryName);

    /// <summary>The GCI folder of memory card slot A.</summary>
    public static string SlotA(string? installDirectory) =>
        Path.Combine(SavesDirectory(installDirectory), SlotADirectoryName);
}

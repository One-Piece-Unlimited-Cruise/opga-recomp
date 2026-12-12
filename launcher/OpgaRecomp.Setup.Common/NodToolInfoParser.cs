using System.Text.RegularExpressions;

namespace OpgaRecomp.Setup.Common;

/// <summary>Disc metadata parsed from `nodtool info`'s stdout.</summary>
public sealed record NodToolDiscInfo(string GameId, string Title, int Revision);

/// <summary>
/// Parses the plain-text stdout of `nodtool info &lt;image&gt;` (nod v2.0.0-alpha.10: nodtool/src/cmd/info.rs, and
/// <c>print_header</c> in nodtool/src/util/shared.rs) and accepts GameCube discs only. nodtool has no JSON output
/// mode. For every disc it prints the container lines (<c>Format:</c>, <c>Lossless:</c>, <c>Verification data:</c>,
/// ...), a blank line, then the disc header:
/// <code>
/// Title: One Piece: Grand Adventure
/// Game ID: GOQEAF
/// Disc 1, Revision 0
/// </code>
/// For a GameCube disc (GameCube magic at 0x1C) nothing follows. A Wii disc (Wii magic at 0x18) gets a
/// <c>Partition N</c> block per partition, with its own tab-indented Title / Game ID lines; an image with neither
/// magic gets an <c>Invalid GC/Wii magic</c> line. Both are refused with a message naming the supported disc.
/// </summary>
public static partial class NodToolInfoParser
{
    public static NodToolDiscInfo Parse(string infoStdout)
    {
        var gameIdMatch = GameIdLine().Match(infoStdout);
        if (!gameIdMatch.Success)
            throw new InvalidOperationException("nodtool did not return disc metadata.");
        var gameId = gameIdMatch.Groups[1].Value;
        if (InvalidMagicLine().IsMatch(infoStdout))
            throw new InvalidDataException(
                $"This image ('{gameId}') is not a GameCube disc (nodtool found no GameCube disc magic). " +
                SupportedDisc);
        if (PartitionLine().IsMatch(infoStdout))
            throw new InvalidDataException(
                $"This image ('{gameId}') is a Wii disc. {ProductNames.GameTitle} is a GameCube game. " + SupportedDisc);
        var titleMatch = TitleLine().Match(infoStdout);
        var revisionMatch = RevisionLine().Match(infoStdout);
        return new NodToolDiscInfo(
            GameId: gameId,
            Title: titleMatch.Success ? titleMatch.Groups[1].Value.TrimEnd('\r') : "",
            Revision: revisionMatch.Success ? int.Parse(revisionMatch.Groups[1].Value) : 0);
    }

    private static string SupportedDisc =>
        $"Use your own dump of the GameCube disc of {ProductNames.GameTitle} ({ProductNames.GameId}).";

    [GeneratedRegex(@"^Game ID: (\S+)", RegexOptions.Multiline)]
    private static partial Regex GameIdLine();

    [GeneratedRegex(@"^Title: (.+)$", RegexOptions.Multiline)]
    private static partial Regex TitleLine();

    [GeneratedRegex(@"^Disc \d+, Revision (\d+)", RegexOptions.Multiline)]
    private static partial Regex RevisionLine();

    /// <summary>The block info.rs prints for each partition of a Wii disc.</summary>
    [GeneratedRegex(@"^Partition \d+\s*$", RegexOptions.Multiline)]
    private static partial Regex PartitionLine();

    /// <summary>info.rs's line for an image with neither console's magic.</summary>
    [GeneratedRegex(@"^Invalid GC/Wii magic", RegexOptions.Multiline)]
    private static partial Regex InvalidMagicLine();
}

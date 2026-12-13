using OpgaRecomp.Setup.Common;

namespace OpgaRecomp.Setup.Windows;

/// <summary>
/// The one path by which a product receives its copied runtime assets, shared by install and repair.
/// Each product gets its own moved (not copied) entry, re-verified against the authoritative identity
/// in case the source changed mid-preparation.
/// </summary>
internal static class RuntimeAssetPublication
{
    public static void AddEntries(List<InstallTransactionEntry> entries, string sourceAssets,
        string preparedRoot, IEnumerable<(string Name, string Destination)> products,
        string expectedFingerprint, string operationDescription, Action<string> diagnostic,
        CancellationToken cancellationToken)
    {
        foreach (var (name, destination) in products)
        {
            cancellationToken.ThrowIfCancellationRequested();
            var preparedProduct = Path.Combine(preparedRoot, name);
            Directory.CreateDirectory(preparedProduct);
            foreach (var (relativePath, fileName) in ProductRuntimeAssets.Files)
            {
                cancellationToken.ThrowIfCancellationRequested();
                var prepared = Path.Combine(preparedProduct, fileName);
                Directory.CreateDirectory(Path.GetDirectoryName(prepared)!);
                File.Copy(ProductRuntimeAssets.SourceFile(sourceAssets, relativePath), prepared);
            }

            if (!ToolkitFingerprint.ProductRuntimeAssetsMatch(preparedProduct, expectedFingerprint,
                    cancellationToken, diagnostic))
            {
                throw new IOException(
                    $"A copied product runtime asset changed while {operationDescription} was being prepared.");
            }

            foreach (var (_, fileName) in ProductRuntimeAssets.Files)
                entries.Add(InstallTransactionEntry.File(Path.Combine(preparedProduct, fileName),
                    Path.Combine(destination, fileName)));
        }
    }
}

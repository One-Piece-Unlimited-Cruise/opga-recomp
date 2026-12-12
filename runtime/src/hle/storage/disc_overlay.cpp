// Disc overlay root discovery. See disc_overlay.h.

#include "hle/storage/disc_overlay.h"

#include "runtime_config.h"
#include "runtime_log.h"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

std::string ComparablePath(const fs::path& path) {
    const std::u8string text = path.lexically_normal().generic_u8string();
    std::string comparable(text.begin(), text.end());
#ifdef _WIN32
    std::transform(comparable.begin(), comparable.end(), comparable.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
#endif
    return comparable;
}

void AddRoot(std::vector<fs::path>& roots, const fs::path& root) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        RT_LOG(RT_TAG_DVD) << "rejected overlay root: " << RuntimeConfigFile::PathToUtf8(root)
                           << " is not a reachable directory" << std::endl;
        return;
    }

    fs::path normalized = fs::weakly_canonical(root, ec);
    if (ec) {
        normalized = root.lexically_normal();
    }

    const std::string comparable = ComparablePath(normalized);
    const bool duplicate = std::any_of(roots.begin(), roots.end(), [&](const fs::path& existing) {
        return ComparablePath(existing) == comparable;
    });
    if (duplicate) {
        return;
    }

    RT_LOG(RT_TAG_DVD) << "overlay root: " << RuntimeConfigFile::PathToUtf8(normalized) << std::endl;
    roots.push_back(std::move(normalized));
}

} // namespace

namespace RuntimeDiscOverlay {

const std::vector<fs::path>& Roots() {
    static const std::vector<fs::path> roots = [] {
        std::vector<fs::path> discovered;
        // Discovery order is precedence order.
        for (const auto& root : RuntimeConfigFile::OverlayRoots()) {
            AddRoot(discovered, RuntimeConfigFile::ResolveRelativeToConfig(root));
        }
        return discovered;
    }();
    return roots;
}

} // namespace RuntimeDiscOverlay

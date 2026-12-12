// Disc overlay roots: host directories shaped like the disc's file tree (the same layout as <dvd_root>/files), named by
// Config.toml [paths] overlay_roots or the command line. The DVD layer registers every file under a root over the
// extracted disc, so a mod replaces or adds disc files without touching data/extract.
//
// This is the part of the old Wii overlay loader the GameCube build keeps: root discovery only. There is no patch XML,
// no savegame redirect (saves live on the memory card, card_bridge.cpp) and no NAND.

#pragma once

#include <filesystem>
#include <vector>

namespace RuntimeDiscOverlay {

// Existing, de-duplicated overlay roots in precedence order (highest priority first). A relative root resolves against
// the Config.toml that named it. Loaded once, thread-safe. The DVD layer applies them in reverse so the first wins.
const std::vector<std::filesystem::path>& Roots();

} // namespace RuntimeDiscOverlay

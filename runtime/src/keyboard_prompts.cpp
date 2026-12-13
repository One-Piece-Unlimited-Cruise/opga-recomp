// keyboard_prompts.cpp - the bundled keyboard / mouse button prompts (see keyboard_prompts.h).
#include "keyboard_prompts.h"

#include "runtime_config.h"
#include "runtime_log.h"

#include <aurora/texture.hpp>
#include <dolphin/gx/GXEnum.h>
#include <dolphin/gx/GXTexture.h>
// Aurora's PNG reader and GX texel decoder: the composite starts from exactly the RGBA aurora would draw.
#include <../lib/gfx/png_io.hpp>
#include <../lib/gfx/texture_convert.hpp>

#include <xxhash.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace KeyboardPrompts {
namespace {

// Below the user's texture_replacements (aurora's directory load uses priority 0).
constexpr int32_t kBundledPriority = -1;

struct Patch {
    aurora::texture::TextureSourceKey key;
    std::vector<uint8_t> rgba;       // width * height * 4, straight RGBA8
    std::vector<uint8_t> composite;  // the registered replacement; aurora keeps a view of it, so it lives here
    std::string name;
    bool registered = false;
};

std::vector<Patch> g_patches;
std::mutex g_patchMutex;
std::atomic<bool> g_patchesPending{false};

std::optional<std::filesystem::path> FindBundleDirectory() {
    std::error_code ec;
    if (const auto executableDirectory = RuntimeConfigFile::ExecutableDirectory()) {
        const auto adjacent = *executableDirectory / "keyboard_prompts";
        if (std::filesystem::is_directory(adjacent, ec)) {
            return adjacent;
        }
    }
    // A build tree run from the repository without the post-build copy.
    for (auto base = std::filesystem::current_path(ec); !base.empty();) {
        const auto sourceTree = base / "runtime" / "assets" / "keyboard_prompts";
        if (std::filesystem::is_directory(sourceTree, ec)) {
            return sourceTree;
        }
        const auto parent = base.parent_path();
        if (parent == base) {
            break;
        }
        base = parent;
    }
    return std::nullopt;
}

void LoadPatches(const std::filesystem::path& directory) {
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".png") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& path : files) {
        const std::string fileName = RuntimeConfigFile::PathToUtf8(path.filename());
        const auto key = aurora::texture::parse_replacement_filename(fileName);
        if (!key || key->hasTlut) {
            RT_LOG(RT_TAG_GX) << "keyboard_prompts: skipping " << fileName
                              << " (not a non-palette replacement name)" << std::endl;
            continue;
        }
        auto image = aurora::gfx::png::load_png_file(path);
        if (!image || image->width != key->width || image->height != key->height ||
            image->data.size() != static_cast<size_t>(key->width) * key->height * 4) {
            RT_LOG(RT_TAG_GX) << "keyboard_prompts: skipping " << fileName
                              << " (unreadable, or not a " << key->width << "x" << key->height << " PNG)"
                              << std::endl;
            continue;
        }
        Patch patch;
        patch.key = *key;
        patch.rgba.assign(image->data.data(), image->data.data() + image->data.size());
        patch.name = fileName;
        g_patches.push_back(std::move(patch));
    }
}

} // namespace

void Initialize() {
    if (!RuntimeConfigFile::KeyboardPrompts()) {
        RT_LOG(RT_TAG_GX) << "keyboard_prompts: off ([video] keyboard_prompts = false)" << std::endl;
        return;
    }
    const auto bundle = FindBundleDirectory();
    if (!bundle) {
        RT_LOG(RT_TAG_GX) << "keyboard_prompts: no keyboard_prompts folder beside the game; the GameCube button "
                             "art stays" << std::endl;
        return;
    }
    size_t replaced = 0;
    std::error_code ec;
    const auto replaceDirectory = *bundle / "replace";
    if (std::filesystem::is_directory(replaceDirectory, ec)) {
        // Kept for the whole run: the registrations stay until shutdown.
        static aurora::texture::ReplacementGroup group;
        group = aurora::texture::load_replacement_directory(replaceDirectory, {.priority = kBundledPriority});
        replaced = group.registrations.size();
    }
    LoadPatches(*bundle / "patch");
    g_patchesPending.store(!g_patches.empty(), std::memory_order_release);
    RT_LOG(RT_TAG_GX) << "keyboard_prompts: " << replaced << " replacements and " << g_patches.size()
                      << " patches from " << RuntimeConfigFile::PathToUtf8(*bundle) << std::endl;
}

void NoteTexture(const void* data, uint32_t width, uint32_t height, uint32_t format) {
    if (data == nullptr || !g_patchesPending.load(std::memory_order_acquire)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_patchMutex);
    std::optional<uint64_t> hash;
    bool pending = false;
    for (auto& patch : g_patches) {
        if (patch.registered) {
            continue;
        }
        pending = true;
        if (patch.key.width != width || patch.key.height != height || patch.key.format != format) {
            continue;
        }
        const uint32_t size = GXGetTexBufferSize(static_cast<u16>(width), static_cast<u16>(height), format,
                                                 GX_FALSE, 0);
        if (!hash) {
            // aurora's source key: XXH64 of the base level as the game stored it (texture_replacement.cpp).
            hash = XXH64(data, size, 0);
        }
        if (*hash != patch.key.textureHash) {
            continue;
        }
        const auto decoded = aurora::gfx::convert_texture(format, width, height, 1,
                                                          {static_cast<const uint8_t*>(data), size});
        const size_t bytes = static_cast<size_t>(width) * height * 4;
        if (decoded.format != wgpu::TextureFormat::RGBA8Unorm || decoded.data.size() < bytes) {
            RT_LOG(RT_TAG_GX) << "keyboard_prompts: " << patch.name << " matched a texture aurora does not decode "
                                 "to RGBA8; left as it is" << std::endl;
            patch.registered = true;
            continue;
        }
        patch.composite.assign(decoded.data.data(), decoded.data.data() + bytes);
        for (size_t i = 0; i < bytes; i += 4) {
            if (patch.rgba[i + 3] == 0xFF) {
                std::copy_n(patch.rgba.data() + i, 4, patch.composite.data() + i);
            }
        }
        aurora::texture::register_replacement(
            patch.key,
            aurora::texture::RawTextureReplacement{
                .bytes = patch.composite,
                .width = width,
                .height = height,
                .mipCount = 1,
                .gxFormat = GX_TF_RGBA8_PC,
                .label = patch.name,
            },
            {.priority = kBundledPriority});
        patch.registered = true;
        RT_LOG(RT_TAG_GX) << "keyboard_prompts: patched " << patch.name << std::endl;
    }
    if (!pending || std::all_of(g_patches.begin(), g_patches.end(), [](const Patch& p) { return p.registered; })) {
        g_patchesPending.store(false, std::memory_order_release);
    }
}

} // namespace KeyboardPrompts

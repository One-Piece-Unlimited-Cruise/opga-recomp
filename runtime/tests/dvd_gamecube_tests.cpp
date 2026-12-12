// Host tests for the GameCube disc model in hle/dvd_contract.h: byte-offset FST parsing and publishing, offset
// resolution, reads that run past a file's end, the system area from boot.bin, and the disc ID.
//
// The synthetic disc mirrors GOQEAF's layout (data/extract/sys/fst.bin): a file at 0x107C4DD8, a directory with two
// files, a file whose end is not 4-aligned (oga2.apf ends at 0x41C26E9F) followed one byte later by the next file at
// 0x41C26EA0, and a last file that ends the disc at 0x57058000.

#include "hle/dvd_contract.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Require(bool value, const std::string& message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

struct FstSpec {
    bool isDirectory;
    std::string name;
    uint32_t word1;  // file: byte offset; directory: parent index
    uint32_t word2;  // file: size; directory: next index
};

std::vector<uint8_t> BuildFst(const std::vector<FstSpec>& entries) {
    std::vector<uint8_t> names(1, 0);
    std::vector<uint8_t> bytes((entries.size() + 1) * 12, 0);
    BigEndian::Write32(bytes.data(), 0, 0x01000000u);
    BigEndian::Write32(bytes.data(), 8, static_cast<uint32_t>(entries.size() + 1));
    for (size_t i = 0; i < entries.size(); ++i) {
        const FstSpec& entry = entries[i];
        const uint32_t nameOffset = static_cast<uint32_t>(names.size());
        names.insert(names.end(), entry.name.begin(), entry.name.end());
        names.push_back(0);
        const size_t at = (i + 1) * 12;
        BigEndian::Write32(bytes.data(), at, (entry.isDirectory ? 0x01000000u : 0u) | nameOffset);
        BigEndian::Write32(bytes.data(), at + 4, entry.word1);
        BigEndian::Write32(bytes.data(), at + 8, entry.word2);
    }
    bytes.insert(bytes.end(), names.begin(), names.end());
    return bytes;
}

// Entry indices: 1 eventeng.afs, 2 movie/, 3 movie/e3demo.sfd, 4 movie/oga2op.sfd, 5 oga2.apf, 6 oga_bgm.afs,
// 7 opening.bnr (GOQEAF's own values).
std::vector<uint8_t> GoqeafLikeFst() {
    return BuildFst({
        {false, "eventeng.afs", 0x107C4DD8u, 0x09BAB800u},
        {true, "movie", 0, 5},
        {false, "e3demo.sfd", 0x1A3705D8u, 0x06AB4800u},
        {false, "oga2op.sfd", 0x20E24DD8u, 0x0825C800u},
        {false, "oga2.apf", 0x290815D8u, 0x18BA58C7u},
        {false, "oga_bgm.afs", 0x41C26EA0u, 0x1542F800u},
        {false, "opening.bnr", 0x570566A0u, 0x00001960u},
    });
}

std::vector<DvdDiscContract::Extent> ExtentsFor(const std::vector<DvdFstContract::FstFile>& files) {
    std::vector<DvdDiscContract::Extent> extents;
    for (size_t i = 0; i < files.size(); ++i) {
        extents.push_back({files[i].discOffset, files[i].size, static_cast<int32_t>(i)});
    }
    DvdDiscContract::SortExtents(extents);
    return extents;
}

void TestParseFstKeepsByteOffsets() {
    const auto files = DvdFstContract::ParseFst(GoqeafLikeFst());
    Require(files.size() == 6, "ParseFst returns the six GOQEAF files");
    if (files.size() != 6) return;
    Require(files[0].dvdPath == "/eventeng.afs" && files[0].discOffset == 0x107C4DD8u,
            "eventeng.afs keeps byte offset 0x107C4DD8");
    Require(files[1].dvdPath == "/movie/e3demo.sfd", "directory names prefix their files");
    Require(files[3].dvdPath == "/oga2.apf" && files[3].discOffset + files[3].size == 0x41C26E9Fu,
            "oga2.apf ends at 0x41C26E9F");
    // A x4 interpretation would push these past 4 GiB; byte offsets keep them in range.
    Require(files[4].dvdPath == "/oga_bgm.afs" && files[4].discOffset == 0x41C26EA0u,
            "oga_bgm.afs keeps byte offset 0x41C26EA0");
    Require(files[5].discOffset + files[5].size == 0x57058000u, "opening.bnr ends the disc at 0x57058000");
    Require(DvdFstContract::ParseFst({}).empty(), "an empty FST parses to nothing");
}

void TestBuildImagePublishesByteOffsets() {
    const std::vector<DvdFstContract::RegisteredFile> registrations = {
        {{}, "/oga_bgm.afs", 0x1542F800u, 0x41C26EA0u},
        {{}, "/movie/oga2op.sfd", 0x0825C800u, 0x20E24DD8u},
        {{}, "/sys/boot.bin", 0x440u, 0},
    };
    const auto image = DvdFstContract::BuildImage(registrations);
    const auto published = DvdFstContract::ParseFst(image.bytes);
    bool sawBgm = false;
    bool sawMovie = false;
    bool sawBoot = false;
    for (const auto& file : published) {
        if (file.dvdPath == "/oga_bgm.afs") sawBgm = file.discOffset == 0x41C26EA0u && file.size == 0x1542F800u;
        if (file.dvdPath == "/movie/oga2op.sfd") sawMovie = file.discOffset == 0x20E24DD8u;
        if (file.dvdPath == "/sys/boot.bin") sawBoot = file.discOffset == 0;
    }
    Require(sawBgm, "published FST word 1 is the byte offset (oga_bgm.afs)");
    Require(sawMovie, "published FST keeps nested files' byte offsets");
    Require(sawBoot, "boot.bin is published at disc offset 0");
}

void TestResolutionUsesBytesOnly() {
    const auto files = DvdFstContract::ParseFst(GoqeafLikeFst());
    const auto extents = ExtentsFor(files);
    Require(!DvdDiscContract::FindOverlap(extents).has_value(), "GOQEAF-like extents do not overlap");

    // DVDReadAsyncPrio passes startAddr + offset. An offset inside oga2.apf resolves to oga2.apf at that byte.
    const uint64_t inApf = 0x290815D8ull + 0x123456ull;
    const auto* apf = DvdDiscContract::FindExtent(extents, inApf);
    Require(apf && files[static_cast<size_t>(apf->entryIndex)].dvdPath == "/oga2.apf",
            "a byte offset inside oga2.apf resolves to oga2.apf");
    if (apf) Require(inApf - apf->start == 0x123456ull, "the file offset is the byte distance from the start");

    // 0x107C4DD8 / 4 = 0x041F1376 lies before every file: a word reading must not resolve.
    Require(DvdDiscContract::FindExtent(extents, 0x107C4DD8u / 4u) == nullptr,
            "a quarter offset does not resolve to any file");
    // The one-byte gap after oga2.apf belongs to no file.
    Require(DvdDiscContract::FindExtent(extents, 0x41C26E9Fu) == nullptr, "the gap byte resolves to no file");
    Require(DvdDiscContract::FindExtent(extents, 0x57058000u) == nullptr, "the disc end resolves to no file");
    Require(DvdDiscContract::DiscEnd(extents) == 0x57058000ull, "DiscEnd is the end of opening.bnr");
}

void TestReadsPastEofContinueOnTheDisc() {
    const auto files = DvdFstContract::ParseFst(GoqeafLikeFst());
    const auto extents = ExtentsFor(files);

    // CRI rounds lengths up to 32 bytes: read the last 7 bytes of oga2.apf as 0x20. The drive returns them, the zero
    // gap byte, then the first 0x18 bytes of oga_bgm.afs.
    const auto plan = DvdDiscContract::PlanRead(extents, 0x41C26E9Fu - 7u, 0x20);
    Require(plan.size() == 3, "past-EOF read splits into file, gap, next file");
    if (plan.size() == 3) {
        Require(files[static_cast<size_t>(plan[0].entryIndex)].dvdPath == "/oga2.apf" &&
                    plan[0].fileOffset == 0x18BA58C7u - 7u && plan[0].length == 7,
                "the first piece is oga2.apf's last 7 bytes");
        Require(plan[1].entryIndex < 0 && plan[1].length == 1, "the gap reads as one zero byte");
        Require(files[static_cast<size_t>(plan[2].entryIndex)].dvdPath == "/oga_bgm.afs" &&
                    plan[2].fileOffset == 0 && plan[2].length == 0x18,
                "the tail is the start of oga_bgm.afs");
    }

    // Past the last file the disc ends; the rest reads as zeros.
    const auto tail = DvdDiscContract::PlanRead(extents, 0x57058000u - 0x10u, 0x20);
    Require(tail.size() == 2 && tail[0].length == 0x10 && tail[1].entryIndex < 0 && tail[1].length == 0x10,
            "a read over the disc end is file bytes then zeros");

    // A read inside one file is one piece.
    const auto inside = DvdDiscContract::PlanRead(extents, 0x107C4DD8u + 0x800u, 0x8000);
    Require(inside.size() == 1 && inside[0].fileOffset == 0x800u && inside[0].length == 0x8000,
            "a read inside a file is a single piece at the byte offset");
}

void TestEmptyFileResolves() {
    std::vector<DvdDiscContract::Extent> extents = {{0x1000, 0, 0}, {0x2000, 0x10, 1}};
    DvdDiscContract::SortExtents(extents);
    const auto* empty = DvdDiscContract::FindExtent(extents, 0x1000);
    Require(empty && empty->entryIndex == 0, "an empty file's handle resolves");
    const auto plan = DvdDiscContract::PlanRead(extents, 0x1000, 0x20);
    Require(plan.size() == 1 && plan[0].entryIndex < 0 && plan[0].length == 0x20, "an empty file reads zeros");
    std::vector<DvdDiscContract::Extent> overlapping = {{0x1000, 0x2000, 0}, {0x2000, 0x10, 1}};
    DvdDiscContract::SortExtents(overlapping);
    Require(DvdDiscContract::FindOverlap(overlapping) == std::optional<size_t>(1), "overlap is detected");
}

void TestSystemAreaAndDiskId() {
    // GOQEAF boot.bin: DOL at 0x20300 (0x420), FST at 0x386000 (0x424).
    std::vector<uint8_t> boot(DvdDiscContract::kBootBinSize, 0);
    BigEndian::Write32(boot.data(), DvdDiscContract::kDolOffsetField, 0x00020300u);
    BigEndian::Write32(boot.data(), DvdDiscContract::kFstOffsetField, 0x00386000u);
    const auto area = DvdDiscContract::SystemAreaOffsets(boot);
    Require(area.has_value(), "boot.bin gives the system area");
    if (area) {
        Require(area->at("/sys/boot.bin") == 0 && area->at("/sys/bi2.bin") == 0x440 &&
                    area->at("/sys/apploader.img") == 0x2440,
                "boot.bin, bi2.bin and the apploader sit at 0, 0x440 and 0x2440");
        Require(area->at("/sys/main.dol") == 0x20300u && area->at("/sys/fst.bin") == 0x386000u,
                "main.dol and fst.bin come from boot.bin 0x420 / 0x424");
    }
    Require(!DvdDiscContract::SystemAreaOffsets(std::vector<uint8_t>(0x20, 0)).has_value(),
            "a truncated boot.bin gives no system area");

    const auto id = DvdDiscContract::SynthesizeDiskId(0x474F5145u /*GOQE*/, 0x4146 /*AF*/);
    Require(id[0] == 'G' && id[1] == 'O' && id[2] == 'Q' && id[3] == 'E' && id[4] == 'A' && id[5] == 'F',
            "disc ID starts with GOQEAF");
    Require(BigEndian::Read32(&id[0x18]) == 0, "disc ID is zero at 0x18");
    Require(BigEndian::Read32(&id[0x1C]) == 0xC2339F3Du, "disc ID has the GameCube magic at 0x1C");
}

} // namespace

int main() {
    TestParseFstKeepsByteOffsets();
    TestBuildImagePublishesByteOffsets();
    TestResolutionUsesBytesOnly();
    TestReadsPastEofContinueOnTheDisc();
    TestEmptyFileResolves();
    TestSystemAreaAndDiskId();
    if (g_failures != 0) {
        std::cerr << g_failures << " DVD GameCube test(s) failed\n";
        return 1;
    }
    std::cout << "dvd_gamecube_tests: all passed\n";
    return 0;
}

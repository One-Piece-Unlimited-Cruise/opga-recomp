// cheats_menu.cpp - the Cheats item in the battle pause menu ([game] cheats_menu, on by default; OPGA_HLE_CHEATS=0
// turns it off for one run). Not in the game: the Dolphin patch BP-001 (programs/CheatsMenu/build.mjs, opga-work
// catalog bp-001-cheats-menu.md) done by the runtime with native wrappers instead of patched DOL words, so the
// translated game stays the retail main.dol. Game facts: vault entities/battle-pause-menu-and-cheats.
//
// The item opens a selector with five toggles: Infinite HP, Infinite Gauge, No Knockdown and Always Defense Break for
// player 1 (fighter 0), and Infinite time (a battle's time limit does not count down). A flips the highlighted one
// and keeps the selector open; B goes back. The flags live in guest RAM, all off at boot, and stay set from battle to
// battle.
//
// Guest memory: the block at the start of the OS arena that system_bridge.cpp keeps free (cheats_menu.h), laid out
// as BP-001's data: flags, selector x offset, selector table, message records, TPL image entries / headers, the
// shared palette and the C4 label textures. The labels are made from the game's own menu-font words in RAM the
// first time the pause menu is built (cheats_labels.cpp), so no game art is shipped.
#include "cheats_menu.h"

#include "abi_bridge.h"
#include "cheats_labels.h"
#include "guest_call.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "opga_hle_switch.h"
#include "runtime_config.h"
#include "runtime_log.h"

#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

using CheatsLabels::kHeight;

// "time" in lower case: the game's menu-font words have no capital T (cheats_labels.cpp SourceWords).
constexpr const char* kCheats[] = {"Infinite HP", "Infinite Gauge", "No Knockdown", "Always Defense Break", "Infinite time"};
constexpr uint32_t kCheatCount = 5;
constexpr uint32_t kLabelCount = 1 + 2 * kCheatCount;  // 0 "Cheats", 1 + 2i "<cheat i>: Off", 2 + 2i "...: On"
enum Cheat : uint32_t { kInfiniteHp = 0, kInfiniteGauge = 1, kNoKnockdown = 2, kDefenseBreak = 3, kInfiniteTime = 4 };

constexpr uint32_t kGroupMenu = 0xB;        // message group of the pause menu's pre-rendered words
constexpr uint32_t kMsgCheats = 0x100;      // our records: 0x100 "Cheats", 0x101 + i cheat i (Off / On by its flag)
constexpr uint32_t kItemCheats = 8;         // pause item type 8 (the unused "Vibration" slot, no case in the dispatch)
constexpr uint32_t kItemLabelTable = 0x803118B8;  // u16 message per item type (main.dol data)
constexpr uint32_t kActionFirst = 0x10;     // selector action 0x10 + i toggles cheat i
constexpr uint32_t kMessageGroups = 0x803E3248;   // *(*(kMessageGroups + 4 * group)) + index * 0x18 = record
constexpr uint32_t kFighters = 0x803F7E18;  // fighter i = *(kFighters + 4i) (r13-0x7F88)
constexpr uint32_t kPads = 0x80392430;      // per player, stride 0x34: +8 trigger (0x8000 A, 0x40 START, 0x10000 B), +0x10 repeat

// Block layout (offsets from CheatsMenu::BlockBase(), as BP-001's section after its code, with room for 8 flag bytes).
constexpr uint32_t kOffFlags = 0x0;
constexpr uint32_t kOffXOffset = 0x8;
constexpr uint32_t kOffTable = 0xC;
static_assert(kCheatCount <= kOffXOffset - kOffFlags, "one flag byte per cheat");
constexpr uint32_t kOffRecords = kOffTable + kCheatCount * 12;
constexpr uint32_t kOffImageEntries = kOffRecords + kLabelCount * 0x18;
constexpr uint32_t kOffTexHeaders = kOffImageEntries + kLabelCount * 8;
constexpr uint32_t kOffPalHeader = kOffTexHeaders + kLabelCount * 0x24;
constexpr uint32_t kOffPalette = (kOffPalHeader + 0xC + 31) & ~31u;
constexpr uint32_t kOffTextures = kOffPalette + 32;

uint32_t Block(uint32_t offset) { return CheatsMenu::BlockBase() + offset; }
bool Flag(uint32_t cheat) { return Memory::Read8(Block(kOffFlags + cheat)) != 0; }

// The first few times each cheat changes something, for the log (a run shows the cheats at work).
void Note(uint32_t cheat, const char* what) {
    static uint32_t counts[kCheatCount] = {};
    if (cheat < kCheatCount && counts[cheat]++ < 3) RT_LOG(RT_TAG_HLE) << "cheats_menu: " << kCheats[cheat] << ": " << what << std::endl;
}

// 0 nothing yet, 1 ready, -1 the labels could not be made (the item stays out of the menu).
int g_state = 0;

uint32_t MenuRecord(uint32_t index) {
    const uint32_t table = Memory::Read32(kMessageGroups + 4 * kGroupMenu);
    if (table == 0) return 0;
    const uint32_t records = Memory::Read32(table);
    return records ? records + index * 0x18 : 0;
}

// One word of the game's pause font: record -> image entry {image header, palette header}; C4, 33 px high.
bool ReadWord(uint32_t message, const char* text, CheatsLabels::SourceWord& out) {
    const uint32_t record = MenuRecord(message);
    if (!record) return false;
    const uint32_t entry = Memory::Read32(record);
    if (!entry) return false;
    const uint32_t header = Memory::Read32(entry), palette = Memory::Read32(entry + 4);
    if (!header || !palette) return false;
    const int h = Memory::Read16(header), w = Memory::Read16(header + 2);
    const uint32_t format = Memory::Read32(header + 4), data = Memory::Read32(header + 8);
    if (h != kHeight || w <= 0 || w > 1024 || format != 8 || !data) return false;
    out.text = text;
    out.width = w;
    out.indices.assign(static_cast<size_t>(w) * h, 0);
    const int tw = (w + 7) / 8, th = (h + 7) / 8;
    uint32_t p = data;
    for (int ty = 0; ty < th; ++ty)
        for (int tx = 0; tx < tw; ++tx)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; x += 2) {
                    const uint8_t b = Memory::Read8(p++);
                    const int X = tx * 8 + x, Y = ty * 8 + y;
                    if (Y < h) {
                        if (X < w) out.indices[Y * w + X] = b >> 4;
                        if (X + 1 < w) out.indices[Y * w + X + 1] = b & 15;
                    }
                }
    const uint32_t entries = Memory::Read16(palette), paletteData = Memory::Read32(palette + 8);
    if (entries < 16 || !paletteData) return false;
    out.palette.clear();
    for (uint32_t k = 0; k < 16; ++k) out.palette.push_back(Memory::Read16(paletteData + 2 * k));
    return true;
}

void WriteBytes(uint32_t address, const std::vector<uint8_t>& bytes) {
    for (size_t i = 0; i < bytes.size(); ++i) Memory::Write8(address + static_cast<uint32_t>(i), bytes[i]);
}

// Builds the block once, the first time the pause menu is built (the font words are in RAM then).
bool EnsureReady() {
    if (g_state != 0) return g_state > 0;
    std::vector<CheatsLabels::SourceWord> words;
    for (const auto& spec : CheatsLabels::SourceWords()) {
        CheatsLabels::SourceWord word;
        if (ReadWord(spec.message, spec.text, word)) words.push_back(std::move(word));
    }
    if (words.empty()) return false;  // the menu font is not loaded yet: try again next time
    const CheatsLabels::Builder builder(words);
    std::vector<std::string> texts{"Cheats"};
    for (const char* name : kCheats) {
        texts.push_back(std::string(name) + ": Off");
        texts.push_back(std::string(name) + ": On");
    }
    std::vector<CheatsLabels::Label> labels;
    uint32_t end = kOffTextures;
    for (const auto& text : texts) {
        auto label = builder.Render(text);
        if (!label) {
            RT_LOG(RT_TAG_HLE) << "cheats_menu: no glyph for \"" << text << "\" in the game's menu font ("
                               << words.size() << " words read); the Cheats item stays out" << std::endl;
            g_state = -1;
            return false;
        }
        end = (end + 31) & ~31u;
        end += static_cast<uint32_t>(label->c4.size());
        labels.push_back(std::move(*label));
    }
    if (end > CheatsMenu::kBlockSize) {
        RT_LOG(RT_TAG_HLE) << "cheats_menu: labels need 0x" << std::hex << end << " bytes, the block has 0x"
                           << CheatsMenu::kBlockSize << std::dec << "; the Cheats item stays out" << std::endl;
        g_state = -1;
        return false;
    }

    // selector x offset: left of the pause column (the game's own submenus use 0.25 from r2-0x5280)
    float xOffset = -0.08f;
    uint32_t xBits;
    std::memcpy(&xBits, &xOffset, 4);
    Memory::Write32(Block(kOffXOffset), xBits);
    // selector entries {action, message << 16, enabled}
    for (uint32_t i = 0; i < kCheatCount; ++i) {
        Memory::Write32(Block(kOffTable + i * 12), kActionFirst + i);
        Memory::Write32(Block(kOffTable + i * 12 + 4), (kMsgCheats + 1 + i) << 16);
        Memory::Write32(Block(kOffTable + i * 12 + 8), 1);
    }
    // shared palette: TPL CLUT header {u16 entries, u8 unpacked, pad, u32 format RGB5A3, u32 data}
    Memory::Write16(Block(kOffPalHeader), 16);
    Memory::Write8(Block(kOffPalHeader + 2), 1);
    Memory::Write8(Block(kOffPalHeader + 3), 0);
    Memory::Write32(Block(kOffPalHeader + 4), 2);
    Memory::Write32(Block(kOffPalHeader + 8), Block(kOffPalette));
    const auto& palette = CheatsLabels::Palette();
    for (uint32_t k = 0; k < 16; ++k) Memory::Write16(Block(kOffPalette + 2 * k), palette[k]);
    uint32_t at = kOffTextures;
    for (uint32_t i = 0; i < kLabelCount; ++i) {
        at = (at + 31) & ~31u;
        const auto& label = labels[i];
        const uint32_t header = Block(kOffTexHeaders + i * 0x24), entry = Block(kOffImageEntries + i * 8);
        const uint32_t record = Block(kOffRecords + i * 0x18);
        for (uint32_t k = 0; k < 0x24; k += 4) Memory::Write32(header + k, 0);
        // TPL image header like the game's own message textures: C4, clamp, linear, unpacked
        Memory::Write16(header, kHeight);
        Memory::Write16(header + 2, static_cast<uint16_t>(label.width));
        Memory::Write32(header + 4, 8);
        Memory::Write32(header + 8, Block(at));
        Memory::Write32(header + 0x14, 1);
        Memory::Write32(header + 0x18, 1);
        Memory::Write32(header + 0x20, 1);
        Memory::Write32(entry, header);
        Memory::Write32(entry + 4, Block(kOffPalHeader));
        // message record {image entry, TPL base (0: not the owner), 0, u32 format 8, u16 W, u16 H, 0}
        for (uint32_t k = 0; k < 0x18; k += 4) Memory::Write32(record + k, 0);
        Memory::Write32(record, entry);
        Memory::Write32(record + 0xC, 8);
        Memory::Write16(record + 0x10, static_cast<uint16_t>(label.width));
        Memory::Write16(record + 0x12, kHeight);
        WriteBytes(Block(at), label.c4);
        at += static_cast<uint32_t>(label.c4.size());
    }
    // The flags start off; the block is outside every game heap, so they keep their value from battle to battle.
    for (uint32_t i = kOffFlags; i < kOffXOffset; ++i) Memory::Write8(Block(i), 0);
    // pause item type 8 shows "Cheats" (main.dol's label for it is message 0x56 "Vibration")
    Memory::Write16(kItemLabelTable + 2 * kItemCheats, kMsgCheats);
    g_state = 1;
    RT_LOG(RT_TAG_HLE) << "cheats_menu: " << kLabelCount << " labels made from " << words.size()
                       << " words of the game's menu font; block 0x" << std::hex << CheatsMenu::BlockBase()
                       << "-0x" << Block(at) << std::dec << std::endl;
    return true;
}

} // namespace

// (1) message lookup FUN_802CC200(group, index): group 0xB, index 0x100..0x100 + kCheatCount -> our records.
extern "C" void OpgaCheats_MessageLookup(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x802CC200;
    if (CheatsMenu::Enabled() && g_state > 0) {
        const int32_t group = static_cast<int16_t>(ctx->gpr[3]), index = static_cast<int16_t>(ctx->gpr[4]);
        if (group == static_cast<int32_t>(kGroupMenu) && index >= static_cast<int32_t>(kMsgCheats) &&
            index <= static_cast<int32_t>(kMsgCheats + kCheatCount)) {
            uint32_t label = 0;
            if (index > static_cast<int32_t>(kMsgCheats)) {
                const uint32_t cheat = static_cast<uint32_t>(index) - kMsgCheats - 1;
                label = 1 + 2 * cheat + (Flag(cheat) ? 1 : 0);
            }
            ctx->gpr[3] = Block(kOffRecords + label * 0x18);
            return;
        }
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x802CC200, OpgaCheats_MessageLookup, "OpgaCheats_MessageLookup");

// (5) battle round tick FUN_800A2EBC: Infinite HP refills P1, Infinite Gauge fills P1's skill charges.
extern "C" void OpgaCheats_BattleTick(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x800A2EBC;
    if (CheatsMenu::Enabled() && g_state > 0 && (Flag(kInfiniteHp) || Flag(kInfiniteGauge))) {
        const uint32_t fighter = Memory::Read32(kFighters);
        if (fighter && (Memory::Read32(fighter + 0x38) & 5) == 5) {
            const uint32_t cp = Memory::Read32(fighter + 0x1E8);  // CHARAPARAM
            if (cp) {
                const int16_t taken = static_cast<int16_t>(Memory::Read16(cp + 0x122));
                const int16_t maxHp = static_cast<int16_t>(Memory::Read16(cp + 0x120));
                if (Flag(kInfiniteHp) && taken < maxHp) {  // a fighter already KO'd is left alone
                    if (taken != 0) Note(kInfiniteHp, "P1 HP refilled");
                    Memory::Write16(cp + 0x122, 0);
                    Memory::Write16(cp + 0x124, static_cast<uint16_t>(maxHp));
                }
                if (Flag(kInfiniteGauge)) OpgaGuest::Call(*ctx, 0x800928F8, {cp, 3});  // +3, capped at the maximum
            }
        }
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x800A2EBC, OpgaCheats_BattleTick, "OpgaCheats_BattleTick");

// (6) HP change FUN_80092F88(cp, amount, ...): damage taken -= amount, so a negative amount is damage. Infinite HP
// turns P1's negative amounts into 0.
extern "C" void OpgaCheats_HpChange(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x80092F88;
    const uint32_t cp = ctx->gpr[3];
    if (CheatsMenu::Enabled() && g_state > 0 && cp && Memory::Read16(cp + 0x132) == 0 && Flag(kInfiniteHp) &&
        static_cast<int16_t>(ctx->gpr[4]) < 0)
    {
        Note(kInfiniteHp, "P1 damage set to 0");
        ctx->gpr[4] = 0;
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80092F88, OpgaCheats_HpChange, "OpgaCheats_HpChange");

// (2) pause item list FUN_8015F70C(work): append item 8 (Cheats) after the mode's items. Nothing after the item
// switch calls out; the rest of the function only lays the rows out (8015FA58-8015FAE8), and its one caller
// FUN_80160CC0 reads them after the return, so the wrapper appends after the original and lays the rows out again
// with the same float steps: f5 = 0.01 + DAT_80311874, row i (0..count+1) at work+0xC+8i = {x, f5*i - 0.5*(f5*(count+1))},
// then row 0's y -= 0.05.
extern "C" void OpgaCheats_PauseItems(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x8015F70C;
    const uint32_t work = ctx->gpr[3];
    GuestFunctions::NextTranslation(kAddress)(ctx);
    if (!CheatsMenu::Enabled() || !work || !EnsureReady()) return;
    const int16_t count = static_cast<int16_t>(Memory::Read16(work + 8));
    if (count < 0 || count >= 8) return;
    Memory::Write32(work + 0x310 + 4 * static_cast<uint32_t>(count), kItemCheats);
    Memory::Write16(work + 8, static_cast<uint16_t>(count + 1));
    constexpr uint32_t kR2 = 0x80400FC0;  // SDA2 base (projects/opga/recomp.yml)
    auto readFloat = [](uint32_t address) { const uint32_t bits = Memory::Read32(address); float f; std::memcpy(&f, &bits, 4); return f; };
    auto writeFloat = [](uint32_t address, float f) { uint32_t bits; std::memcpy(&bits, &f, 4); Memory::Write32(address, bits); };
    const float step = readFloat(kR2 - 0x5278) + readFloat(0x80311874);     // fadds f5
    const float half = readFloat(kR2 - 0x527C), x = readFloat(kR2 - 0x5268), lift = readFloat(kR2 - 0x5264);
    const int rows = count + 1;  // the new count
    const float span = half * (step * static_cast<float>(rows + 1));          // fmuls, fmuls
    for (int i = 0; i < rows + 2; ++i) {
        const float y = static_cast<float>(std::fma(static_cast<double>(step), static_cast<double>(i), -static_cast<double>(span)));  // fmsubs
        writeFloat(work + 0xC + 8 * static_cast<uint32_t>(i), x);
        writeFloat(work + 0x10 + 8 * static_cast<uint32_t>(i), y);
    }
    writeFloat(work + 0x10, readFloat(work + 0x10) - lift);
}
REGISTER_NATIVE_WRAPPER_AS(0x8015F70C, OpgaCheats_PauseItems, "OpgaCheats_PauseItems");

// (3) pause item dispatch FUN_8015FBA8(task): A on item 8 opens the selector with the cheat table. Item 8 has no case
// in the game's switch, so it falls to the common end (801602F8): with +0x30C set it confirms (sound 1, +0xF0 = 0,
// +0x358 = 8), as for the game's own selectors. The wrapper opens the selector first, on exactly the frame the
// original would take its A path (work +0xE8 == 0, +0xF0 != 0, +0xE4 == 0, trigger A without START, the cursor
// object ready), then lets the original run.
extern "C" void OpgaCheats_PauseDispatch(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x8015FBA8;
    const uint32_t task = ctx->gpr[3];
    const uint32_t work = task ? Memory::Read32(task + 0x14) : 0;
    if (CheatsMenu::Enabled() && g_state > 0 && work && Memory::Read32(work + 0xE8) == 0 &&
        Memory::Read32(work + 0xF0) != 0 && Memory::Read32(work + 0xE4) == 0) {
        const uint32_t player = Memory::Read32(work + 4);
        const uint32_t trigger = Memory::Read32(kPads + 0x34 * player + 8);
        const int16_t cursor = static_cast<int16_t>(Memory::Read16(work + 2));
        if ((trigger & 0x8000) && !(trigger & 0x40) && cursor >= 0 && cursor < 8 &&
            Memory::Read32(work + 0x310 + 4 * static_cast<uint32_t>(cursor)) == kItemCheats &&
            OpgaGuest::Call(*ctx, 0x8016E890, {Memory::Read32(work + 0x354)}) != 0) {
            const uint32_t xBits = Memory::Read32(Block(kOffXOffset));
            float xOffset;
            std::memcpy(&xOffset, &xBits, 4);
            // FUN_8015F4BC(f1 x offset, task, player, table, count, pos, initial cursor, cursor object)
            const uint32_t selector = OpgaGuest::Call(*ctx, 0x8015F4BC,
                {task, player, Block(kOffTable), kCheatCount, work + (static_cast<uint32_t>(cursor) + 1) * 0xC + 0x5C, 0,
                 work + 0x338},
                {static_cast<double>(xOffset)});
            Memory::Write32(work + 0x30C, selector);
        }
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8015FBA8, OpgaCheats_PauseDispatch, "OpgaCheats_PauseDispatch");

// (4) selector update FUN_8015EA5C(task): A on an entry with action 0x10 + i toggles cheat i and keeps the selector
// open. The original's A path (work +0x18 != 0, +0x1C == 0, trigger A) would close it with that action; the wrapper
// flips the flag, hides this frame's trigger / repeat words from the original (it then only highlights and lays the
// entries out) and plays the confirm sound the game plays for A (FUN_800A6040(1), FUN_800A75A8(0, 1)).
extern "C" void OpgaCheats_SelectorUpdate(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x8015EA5C;
    const uint32_t task = ctx->gpr[3];
    const uint32_t work = task ? Memory::Read32(task + 0x14) : 0;
    if (CheatsMenu::Enabled() && g_state > 0 && work && Memory::Read32(work + 0x18) != 0 &&
        Memory::Read32(work + 0x1C) == 0) {
        const uint32_t pad = kPads + 0x34 * Memory::Read32(work);
        const uint32_t cursor = Memory::Read32(work + 0xC);
        const uint32_t action = cursor < 0x20 ? Memory::Read32(work + 0x4F8 + 0xC * cursor) : 0;
        if ((Memory::Read32(pad + 8) & 0x8000) && action >= kActionFirst && action < kActionFirst + kCheatCount) {
            const uint32_t flag = Block(kOffFlags + action - kActionFirst);
            Memory::Write8(flag, Memory::Read8(flag) ^ 1);
            RT_LOG(RT_TAG_HLE) << "cheats_menu: " << kCheats[action - kActionFirst] << (Memory::Read8(flag) ? " on" : " off") << std::endl;
            const uint32_t trigger = Memory::Read32(pad + 8), repeat = Memory::Read32(pad + 0x10);
            Memory::Write32(pad + 8, 0);
            Memory::Write32(pad + 0x10, 0);
            GuestFunctions::NextTranslation(kAddress)(ctx);
            Memory::Write32(pad + 8, trigger);
            Memory::Write32(pad + 0x10, repeat);
            OpgaGuest::Call(*ctx, 0x800A6040, {1});
            OpgaGuest::Call(*ctx, 0x800A75A8, {0, 1});
            return;
        }
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8015EA5C, OpgaCheats_SelectorUpdate, "OpgaCheats_SelectorUpdate");

// (7) No Knockdown, FUN_8003EA30(fighter): the hit-reaction state. When a hit is pending (FUN_8004558C: the byte at
// *(r13-0x7824) = *(0x803F857C) without bit 0x40), it picks the reaction +0x68F4 inline from +0x1FD8 (the attack's
// reaction), forced to 10 by +0x22C & 0x20000, raised to 0xD by the stun meter (+0x2040 > 0x31CD on 10) or the
// three-hit counter (s8 +0x2076[s8 +0x2075] > 2); in the air (+0x2A8 & 0x40 clear) a 0xB / 0xC also knocks down,
// any other reaction becomes 6. Before the original runs, a pending hit on fighter 0 gets those inputs set to a
// flinch: +0x1FD8 = 2 (2 on the ground, 6 in the air, BP-001's choice), the 0x20000 / 0x80000 bits of +0x22C cleared,
// a full three-hit counter reset, the knockback vector source +0x1FE8..+0x1FF0 zeroed (restored after, with
// +0x1FD8). The game then runs its own path for that reaction. A hit that KOs is left alone, as BP-001 did: the KO is
// predicted from P1's HP (CHARAPARAM +0x120 max, +0x122 taken) and the hit's damage (s16 +0x2028).
extern "C" void OpgaCheats_HitReaction(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x8003EA30;
    const uint32_t fighter = ctx->gpr[3];
    if (!(CheatsMenu::Enabled() && g_state > 0 && fighter && Flag(kNoKnockdown) && Memory::Read32(fighter + 8) == 0)) {
        GuestFunctions::NextTranslation(kAddress)(ctx);
        return;
    }
    const uint32_t pending = Memory::Read32(0x803F857C);
    const uint32_t cp = Memory::Read32(fighter + 0x1E8);
    bool knockdown = false;
    if (pending && !(Memory::Read8(pending) & 0x40) && cp) {
        const uint32_t reaction = Memory::Read32(fighter + 0x1FD8);
        const bool air = (Memory::Read32(fighter + 0x2A8) & 0x40) == 0;
        const uint32_t flags = Memory::Read32(fighter + 0x22C);
        const int8_t slot = static_cast<int8_t>(Memory::Read8(fighter + 0x2075));
        const bool counterFull = slot >= 0 && static_cast<int8_t>(Memory::Read8(fighter + 0x2076 + slot)) >= 2;
        knockdown = reaction == 9 || reaction == 10 || reaction == 0xD || (air && (reaction == 0xB || reaction == 0xC)) ||
                    (flags & 0x20000) || counterFull;
        if (knockdown) {
            const int32_t maxHp = static_cast<int16_t>(Memory::Read16(cp + 0x120));
            const int32_t taken = static_cast<int16_t>(Memory::Read16(cp + 0x122));
            const int32_t damage = Flag(kInfiniteHp) ? 0 : -static_cast<int16_t>(Memory::Read16(fighter + 0x2028));
            if (maxHp - (taken - damage) < 1) knockdown = false;  // KO: the game's own reaction
        }
        if (knockdown) {
            Note(kNoKnockdown, "P1 knockdown turned into a flinch");
            const uint32_t vector[3] = {Memory::Read32(fighter + 0x1FE8), Memory::Read32(fighter + 0x1FEC),
                                        Memory::Read32(fighter + 0x1FF0)};
            Memory::Write32(fighter + 0x1FD8, 2);
            Memory::Write32(fighter + 0x22C, flags & ~(0x20000u | 0x80000u));
            if (counterFull) Memory::Write8(fighter + 0x2076 + slot, 0xFF);  // the hit's increment makes it 0
            for (uint32_t k = 0; k < 3; ++k) Memory::Write32(fighter + 0x1FE8 + 4 * k, 0);
            GuestFunctions::NextTranslation(kAddress)(ctx);
            Memory::Write32(fighter + 0x1FD8, reaction);
            for (uint32_t k = 0; k < 3; ++k) Memory::Write32(fighter + 0x1FE8 + 4 * k, vector[k]);
            return;
        }
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x8003EA30, OpgaCheats_HitReaction, "OpgaCheats_HitReaction");

// (8) Always Defense Break, FUN_800543A0(defender hit object, hit info): the hit result +0x80 is chosen inline
// (80054714-80054810) from the attack (atk = *(info), type *(atk)): 4 for a type 5 / 6 / 0xB / 0xC hit on a defender
// with +0x34 & 0x2000, 5 for types 0xD / 0x16 / 0x17, 0 if not guarding (+0x3C & 2 clear), then 1 - the game's own
// guard break - when the attack has +0xC & 1, else 6 (+0xC & 2) or 2 / 3 (guard). When player 1's fighter is the
// hitter (*(info + 4): +8 == 1 fighter, +0xC == 0 player 1) and the defender guards, the wrapper sets the attack's
// guard-break bit (and for a result-4 hit makes the defender a plain guard) for the call, so the game picks 1 and
// runs its own guard break, then puts the bits back.
extern "C" void OpgaCheats_HitResult(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x800543A0;
    const uint32_t defender = ctx->gpr[3], info = ctx->gpr[4];
    const uint32_t attack = info ? Memory::Read32(info) : 0, hitter = info ? Memory::Read32(info + 4) : 0;
    if (!(CheatsMenu::Enabled() && g_state > 0 && Flag(kDefenseBreak) && defender && attack && hitter &&
          Memory::Read32(hitter + 8) == 1 && Memory::Read32(hitter + 0xC) == 0)) {
        GuestFunctions::NextTranslation(kAddress)(ctx);
        return;
    }
    const uint32_t type = Memory::Read32(attack), attackFlags = Memory::Read32(attack + 0xC);
    const uint32_t d34 = Memory::Read32(defender + 0x34), d3c = Memory::Read32(defender + 0x3C);
    const bool result4 = (d34 & 0x2000) && (type == 5 || type == 6 || type == 0xB || type == 0xC);
    const bool special = type == 0 || type == 2 || type == 0xD || type == 0x16 || type == 0x17;
    if (special || (attackFlags & 3) || (!result4 && !(d3c & 2))) {
        GuestFunctions::NextTranslation(kAddress)(ctx);
        return;
    }
    Note(kDefenseBreak, "P1's guarded hit turned into a guard break");
    Memory::Write32(attack + 0xC, attackFlags | 1);
    if (result4) {
        Memory::Write32(defender + 0x34, d34 & ~0x2000u);
        Memory::Write32(defender + 0x3C, d3c | 2);
    }
    GuestFunctions::NextTranslation(kAddress)(ctx);
    Memory::Write32(attack + 0xC, (Memory::Read32(attack + 0xC) & ~1u) | (attackFlags & 1));
    if (result4) {
        Memory::Write32(defender + 0x34, Memory::Read32(defender + 0x34) | (d34 & 0x2000));
        Memory::Write32(defender + 0x3C, (Memory::Read32(defender + 0x3C) & ~2u) | (d3c & 2));
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800543A0, OpgaCheats_HitResult, "OpgaCheats_HitResult");

// (9) Infinite time, FUN_800A2C38(round controller): the battle clock. Unless param-block flags 0x7E / 0x10 /
// 0x8000000 (no limit) are set or the time is already below 0, it subtracts 10/9 (0x803FA180) from the remaining time,
// a float at controller +0xC, copies it to param +0x194 (*(0x803F85A0)), shows (int) of it on the HUD clock, and at
// <= 0 ends the round (time up). Every timed rule that ends on the clock reads it through here or +0x194. With the cheat
// on, the wrapper adds the step before the call, so the game runs its own tick (HUD refresh, no time up) on an
// unchanged time, then puts the exact value back at +0xC and +0x194.
extern "C" void OpgaCheats_BattleClock(CpuContext* ctx) {
    constexpr uint32_t kAddress = 0x800A2C38;
    constexpr uint32_t kStep = 0x803FA180;   // float 10/9 per tick
    constexpr uint32_t kParams = 0x803F85A0; // battle parameter block pointer (r13-0x7800)
    const uint32_t ctrl = ctx->gpr[3];
    auto readFloat = [](uint32_t address) { const uint32_t bits = Memory::Read32(address); float f; std::memcpy(&f, &bits, 4); return f; };
    auto writeFloat = [](uint32_t address, float f) { uint32_t bits; std::memcpy(&bits, &f, 4); Memory::Write32(address, bits); };
    if (!(CheatsMenu::Enabled() && g_state > 0 && ctrl && Flag(kInfiniteTime))) {
        GuestFunctions::NextTranslation(kAddress)(ctx);
        return;
    }
    const uint32_t savedBits = Memory::Read32(ctrl + 0xC);
    float saved;
    std::memcpy(&saved, &savedBits, 4);
    if (!(saved >= 0.0f)) {  // time already up (or NaN): the game's own path
        GuestFunctions::NextTranslation(kAddress)(ctx);
        return;
    }
    const float raised = saved + readFloat(kStep);
    writeFloat(ctrl + 0xC, raised);
    GuestFunctions::NextTranslation(kAddress)(ctx);
    const bool ticked = Memory::Read32(ctrl + 0xC) != [&] { uint32_t b; std::memcpy(&b, &raised, 4); return b; }();
    Memory::Write32(ctrl + 0xC, savedBits);
    if (ticked) {
        const uint32_t params = Memory::Read32(kParams);
        if (params) Memory::Write32(params + 0x194, savedBits);
        Note(kInfiniteTime, ("battle clock held at " + std::to_string(static_cast<int>(saved))).c_str());
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x800A2C38, OpgaCheats_BattleClock, "OpgaCheats_BattleClock");

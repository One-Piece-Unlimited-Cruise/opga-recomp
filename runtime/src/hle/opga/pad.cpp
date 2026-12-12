// GameCube PAD library on aurora's PAD layer (aurora::pad: SDL gamepads plus keyboard bindings). In hle/opga/
// because its new addresses are GOQEAF's own (tools/rebind-runtime.mjs leaves that folder alone).
//
// OPGA reads its controls through PAD. The game's controller poll 80257BFC calls PADRead, PADClampCircle (runs
// translated on the returned array), a four-pad loop, PADReset for channels reporting PAD_ERR_NO_CONTROLLER and
// PADControlMotor; PADInit 80205C2C runs at boot. These replacements route PADInit / PADRead / PADControlMotor /
// PADReset / PADRecalibrate to aurora.
//
// Guest PADStatus (GameCube SDK, 12 bytes, big-endian): button u16 +0x0, stickX s8 +0x2, stickY +0x3, substickX +0x4,
// substickY +0x5, triggerL u8 +0x6, triggerR +0x7, analogA +0x8, analogB +0x9, err s8 +0xA, pad +0xB. aurora's PC
// PADStatus adds an extButton word, so each entry is copied field by field.
//
// Keyboard (port 0): aurora starts with no keys bound, so PADInit installs Dolphin's GameCube keyboard defaults
// before aurora reads the user's saved bindings (<user data>/keyboard_bindings.dat, which wins):
//   arrows = main stick, I / J / K / L = C-stick, T / F / G / H = D-pad, X = A, Z = B, C = X, S = Y, D = Z,
//   Q = L, W = R, Return = Start.
//
// OPGA_PAD_SCRIPT (testing): timed button presses OR'd into port 0, "seconds:BUTTON[+BUTTON]:duration;..." counted
// from the first PADRead, e.g. "4:A:0.2;6:START:0.2". Buttons: A B X Y Z L R START UP DOWN LEFT RIGHT.
#include "hle_stubs.h"
#include "input_bindings.h"
#include "memory.h"
#include "runtime_log.h"

#include <SDL3/SDL_scancode.h>
#include <dolphin/pad.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {
std::atomic<bool> g_rumbleEnabled{true};

constexpr uint32_t kGuestPadStatusSize = 0xCu;

PADDefaultKeyBindings DolphinKeyboardDefaults()
{
    PADDefaultKeyBindings bindings{};
    const PADKeyButtonBinding buttons[PAD_BUTTON_COUNT] = {
        {SDL_SCANCODE_X, PAD_BUTTON_A},       {SDL_SCANCODE_Z, PAD_BUTTON_B},
        {SDL_SCANCODE_C, PAD_BUTTON_X},       {SDL_SCANCODE_S, PAD_BUTTON_Y},
        {SDL_SCANCODE_D, PAD_TRIGGER_Z},      {SDL_SCANCODE_Q, PAD_TRIGGER_L},
        {SDL_SCANCODE_W, PAD_TRIGGER_R},      {SDL_SCANCODE_RETURN, PAD_BUTTON_START},
        {SDL_SCANCODE_T, PAD_BUTTON_UP},      {SDL_SCANCODE_G, PAD_BUTTON_DOWN},
        {SDL_SCANCODE_F, PAD_BUTTON_LEFT},    {SDL_SCANCODE_H, PAD_BUTTON_RIGHT},
    };
    const PADKeyAxisBinding axes[PAD_AXIS_COUNT] = {
        {SDL_SCANCODE_RIGHT, PAD_AXIS_LEFT_X_POS, 100}, {SDL_SCANCODE_LEFT, PAD_AXIS_LEFT_X_NEG, 100},
        {SDL_SCANCODE_UP, PAD_AXIS_LEFT_Y_POS, 100},    {SDL_SCANCODE_DOWN, PAD_AXIS_LEFT_Y_NEG, 100},
        {SDL_SCANCODE_L, PAD_AXIS_RIGHT_X_POS, 100},    {SDL_SCANCODE_J, PAD_AXIS_RIGHT_X_NEG, 100},
        {SDL_SCANCODE_I, PAD_AXIS_RIGHT_Y_POS, 100},    {SDL_SCANCODE_K, PAD_AXIS_RIGHT_Y_NEG, 100},
        {SDL_SCANCODE_Q, PAD_AXIS_TRIGGER_L, 100},      {SDL_SCANCODE_W, PAD_AXIS_TRIGGER_R, 100},
    };
    std::memcpy(bindings.buttons, buttons, sizeof(buttons));
    std::memcpy(bindings.axes, axes, sizeof(axes));
    return bindings;
}

// OPGA_PAD_SCRIPT ----------------------------------------------------------------------------------------------
struct ScriptedPress {
    double start;
    double duration;
    uint16_t buttons;
};

uint16_t ButtonByName(const std::string& name)
{
    static const struct { const char* name; uint16_t bit; } kButtons[] = {
        {"A", PAD_BUTTON_A},         {"B", PAD_BUTTON_B},       {"X", PAD_BUTTON_X},
        {"Y", PAD_BUTTON_Y},         {"Z", PAD_TRIGGER_Z},      {"L", PAD_TRIGGER_L},
        {"R", PAD_TRIGGER_R},        {"START", PAD_BUTTON_START}, {"UP", PAD_BUTTON_UP},
        {"DOWN", PAD_BUTTON_DOWN},   {"LEFT", PAD_BUTTON_LEFT}, {"RIGHT", PAD_BUTTON_RIGHT},
    };
    std::string upper;
    for (char c : name) {
        if (c != ' ') upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    for (const auto& b : kButtons) {
        if (upper == b.name) return b.bit;
    }
    RT_LOGF(RT_TAG_HLE, "PAD: OPGA_PAD_SCRIPT has an unknown button \"%s\"\n", name.c_str());
    return 0;
}

std::vector<ScriptedPress> ParseScript(const char* text)
{
    std::vector<ScriptedPress> presses;
    std::string all = text ? text : "";
    size_t pos = 0;
    while (pos < all.size()) {
        size_t end = all.find(';', pos);
        if (end == std::string::npos) end = all.size();
        const std::string item = all.substr(pos, end - pos);
        pos = end + 1;
        const size_t c1 = item.find(':');
        const size_t c2 = c1 == std::string::npos ? std::string::npos : item.find(':', c1 + 1);
        if (c2 == std::string::npos) continue;
        ScriptedPress press{std::atof(item.substr(0, c1).c_str()), std::atof(item.substr(c2 + 1).c_str()), 0};
        std::string names = item.substr(c1 + 1, c2 - c1 - 1);
        size_t p = 0;
        while (p <= names.size()) {
            size_t q = names.find('+', p);
            if (q == std::string::npos) q = names.size();
            press.buttons |= ButtonByName(names.substr(p, q - p));
            p = q + 1;
        }
        if (press.buttons != 0 && press.duration > 0) presses.push_back(press);
    }
    return presses;
}

uint16_t ScriptedButtons()
{
    static const std::vector<ScriptedPress> script = ParseScript(std::getenv("OPGA_PAD_SCRIPT"));
    if (script.empty()) return 0;
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    const double now = std::chrono::duration<double>(Clock::now() - start).count();
    uint16_t buttons = 0;
    for (const ScriptedPress& press : script) {
        if (now >= press.start && now < press.start + press.duration) buttons |= press.buttons;
    }
    static uint16_t lastLogged = 0;
    if (buttons != lastLogged) {
        lastLogged = buttons;
        RT_LOGF(RT_TAG_HLE, "PAD: script buttons 0x%04X at %.2f s\n", buttons, now);
    }
    return buttons;
}

void WriteGuestStatus(uint32_t addr, const PADStatus& status)
{
    Memory::Write16(addr + 0x0u, status.button);
    Memory::Write8(addr + 0x2u, static_cast<uint8_t>(status.stickX));
    Memory::Write8(addr + 0x3u, static_cast<uint8_t>(status.stickY));
    Memory::Write8(addr + 0x4u, static_cast<uint8_t>(status.substickX));
    Memory::Write8(addr + 0x5u, static_cast<uint8_t>(status.substickY));
    Memory::Write8(addr + 0x6u, status.triggerL);
    Memory::Write8(addr + 0x7u, status.triggerR);
    Memory::Write8(addr + 0x8u, status.analogA);
    Memory::Write8(addr + 0x9u, status.analogB);
    Memory::Write8(addr + 0xAu, static_cast<uint8_t>(status.err));
    Memory::Write8(addr + 0xBu, 0);
}
} // namespace

// Vibration switch set from the settings overlay.
extern "C" bool PAD_HLE_RumbleEnabled()
{
    return g_rumbleEnabled.load(std::memory_order_relaxed);
}

extern "C" void PAD_HLE_SetRumbleEnabled(bool enabled)
{
    g_rumbleEnabled.store(enabled, std::memory_order_relaxed);
}

// BOOL PADInit(void)
extern "C" uint32_t PAD__Init_HLE()
{
    static std::once_flag once;
    std::call_once(once, [] {
        const PADDefaultKeyBindings defaults = DolphinKeyboardDefaults();
        PADSetDefaultKeyBindings(0, &defaults);
    });
    const BOOL ok = PADInit();
    PADSetKeyboardActive(0, TRUE);
    RT_LOG(RT_TAG_HLE) << "PAD: initialized (aurora PAD, keyboard on port 0)" << std::endl;
    return ok ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(80205C2C, PAD__Init_HLE, uint32_t, (), ());

// u32 PADRead(PADStatus status[4]): returns the motor-support bits.
extern "C" uint32_t PAD__Read_HLE(uint32_t statusArray)
{
    if (statusArray == 0 || !Memory::Contains(statusArray, kGuestPadStatusSize * PAD_CHANMAX)) return 0;
    PADStatus status[PAD_CHANMAX]{};
    const uint32_t motorBits = PADRead(status);
    if (InputBindings::InputBlocked()) {
        // The settings overlay has the controls: the game sees an idle controller.
        for (PADStatus& s : status) {
            const s8 err = s.err;
            std::memset(&s, 0, sizeof(s));
            s.err = err;
        }
    }
    if (const uint16_t scripted = ScriptedButtons(); scripted != 0) {
        status[0].button |= scripted;
        status[0].err = PAD_ERR_NONE;
    }
    for (uint32_t i = 0; i < PAD_CHANMAX; ++i) WriteGuestStatus(statusArray + i * kGuestPadStatusSize, status[i]);
    // Log port 0's guest entry, read back from guest memory, whenever its buttons change (layout check).
    static uint16_t lastButtons = 0;
    if (const uint16_t guestButtons = Memory::Read16(statusArray); guestButtons != lastButtons) {
        lastButtons = guestButtons;
        char bytes[3 * kGuestPadStatusSize + 1] = {};
        for (uint32_t b = 0; b < kGuestPadStatusSize; ++b) {
            std::snprintf(bytes + 3 * b, 4, "%02X ", Memory::Read8(statusArray + b));
        }
        RT_LOGF(RT_TAG_HLE, "PAD: PADRead port 0 at 0x%08X = %s\n", statusArray, bytes);
    }
    return motorBits;
}
PPC_NATIVE_OVERRIDE(80205D7C, PAD__Read_HLE, uint32_t, (uint32_t statusArray), (statusArray));

// void PADControlMotor(s32 chan, u32 command)
extern "C" void PAD__ControlMotor_HLE(uint32_t chan, uint32_t command)
{
    if (chan >= PAD_CHANMAX) return;
    if (!g_rumbleEnabled.load(std::memory_order_relaxed) && command == PAD_MOTOR_RUMBLE) command = PAD_MOTOR_STOP;
    PADControlMotor(chan, command);
}
PPC_NATIVE_OVERRIDE_VOID(8020607C, PAD__ControlMotor_HLE, (uint32_t chan, uint32_t command), (chan, command));

extern "C" uint32_t PAD__Reset_HLE(uint32_t mask)
{
    return PADReset(mask) ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(80205A08, PAD__Reset_HLE, uint32_t, (uint32_t mask), (mask));

extern "C" uint32_t PAD__Recalibrate_HLE(uint32_t mask)
{
    return PADRecalibrate(mask) ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(80205B18, PAD__Recalibrate_HLE, uint32_t, (uint32_t mask), (mask));

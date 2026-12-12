// Switches for the OPGA HLE modules in hle/opga/.
//
// Every module is on by default. The environment variable OPGA_HLE_<MODULE>=0 turns one off for a run:
//   OPGA_HLE_STATUS=0       no once-per-second "[opga] status" line (milestone lines stay)
// Engine modules for One Piece Grand Adventure get a switch here as they are written. Register them with the
// REGISTER_NATIVE_*_AS forms, which keep the base translation of the address (the translator only drops it for
// PPC_NATIVE_OVERRIDE / REGISTER_NATIVE_FUNCTION), so a switched-off native calls GuestFunctions::BaseTranslation /
// NextTranslation and the game's own code runs.
#pragma once

#include <cstdlib>

inline bool OpgaHleEnabled(const char* envName) {
    const char* v = std::getenv(envName);
    return !(v && v[0] == '0');
}

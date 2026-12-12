#pragma once

// Input gate set by the settings overlay: while the F10 bar, a prompt, the startup cover or the controller
// setup wizard is open, game input is held back: PADRead (hle/opga/pad.cpp) hands the game an idle GameCube
// controller on every port.
namespace InputBindings {

void SetInputBlocked(bool blocked) noexcept;
bool InputBlocked() noexcept;

} // namespace InputBindings

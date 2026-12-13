#pragma once

#include <cstdint>

// The bundled keyboard / mouse button prompts ([video] keyboard_prompts, on by default).
//
// keyboard_prompts/ beside the executable (runtime/assets/keyboard_prompts in the source tree, written by
// programs/ButtonPrompts/gen.cs) holds two kinds of file, both named the way aurora names a replacement
// (tex1_<w>x<h>_<texel hash>[_<tlut hash>]_<format>.png):
//   replace/  whole textures drawn from scratch (the Command Chart glyphs, the clash overlay letters). They are
//             registered with aurora below the user's own texture_replacements, which therefore win.
//   patch/    only what changes on a game texture that keeps the rest of its art (the Secret Attack clash labels:
//             the inside of the button ring). An opaque patch texel replaces the game's, a transparent one keeps
//             it. The game's texture is never shipped: the composite is made from the texels the game loads, the
//             first time a matching texture object is initialised, and registered with aurora then.
namespace KeyboardPrompts {

// After aurora_initialize. Reads the setting and loads both folders; does nothing when the setting is off.
void Initialize();

// Called wherever the runtime gives aurora a non-palette GXTexObj (GXInitTexObj and its re-init on load).
// Cheap when the size and format match no patch.
void NoteTexture(const void* data, uint32_t width, uint32_t height, uint32_t format);

} // namespace KeyboardPrompts

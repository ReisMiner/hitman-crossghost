#pragma once

// Tells the player when a newer CrossGhost release exists.
//
// When the mod loads, a background thread asks the release server for the
// latest release tag and compares it with the tag this DLL was built as
// (GHOST_VERSION). Local builds have no tag and skip the check. A newer
// release shows a small window while the SDK menu is open, until the player
// dismisses it (once per game session); its button opens the Nexus Mods page
// in the browser.

namespace ghost::update {

// Once per process; later calls do nothing. The DLL must already be pinned
// (plugin_entry.cpp), because the check thread runs this module's code.
void StartCheck();

// From each plugin's OnDrawUI (render thread). Draws the window while the SDK
// menu is open (`hasFocus`) and a newer release is known.
void DrawNotice(bool hasFocus);

} // namespace ghost::update

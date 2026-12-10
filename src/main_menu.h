#pragma once

class IPluginInterface;

namespace ghost {

// Tracks whether the player is on the interactive main menu, where Ghost Mode
// lobbies are hosted and joined. Two event-driven signals, no polling:
//  - the primary scene is the frontend main menu and has finished loading;
//  - the game has fetched its Hub page, which it only does after logging in.
//    The login screen is part of the main menu scene, so the scene alone is
//    not enough.
void StartMainMenuTracking(IPluginInterface* plugin);  // from Init()
void SyncMainMenuState();                             // from OnEngineInitialized()
void StopMainMenuTracking(IPluginInterface* plugin);  // from the destructor

// nullptr while hosting and joining may start; otherwise the reason for the UI.
const char* MainMenuBlocker();

// The main menu scene is loaded and playing (the title screen included).
bool OnMainMenuScene();

// The game is logging in again (server switch): Host and Join wait for the
// Hub page of the new login.
void ResetLoginTracking();

} // namespace ghost

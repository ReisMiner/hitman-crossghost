#pragma once

// Disabling CrossGhost in the SDK's mod list: the SDK deletes the plugin at
// once, but logging in to IOI again takes the game several frames. When the
// game is logged in to a CrossGhost server on the main menu, the plugin hands
// the session to a departure, which logs the game out and in again from a
// frame update of its own (the steps of a server switch, with IOI's backend
// already restored). The DLL stays loaded (plugin_entry.cpp), so that frame
// update stays registered, idle between departures.
//
// Enabling CrossGhost again meanwhile creates a new plugin; its switch waits
// for this login to settle before moving the game back.

#include "backend/menu_cache.h"
#include "backend/online_session.h"

namespace ghost::departure {

// Plugin destructor (SDK UI thread), after IOI's backend was restored. False
// when a departure is still running; nothing was changed then.
bool Begin(const OnlineSession& session, const MenuTemplateCache& menuCache);

} // namespace ghost::departure

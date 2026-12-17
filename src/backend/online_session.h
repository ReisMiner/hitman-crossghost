#pragma once

// The game's online manager globals: its state and the request word the
// game's own menus write to log out or log in.

#include "backend/backend_layouts.h"

#include <cstdint>

namespace ghost {

class OnlineSession {
public:
    // Checks that the build's code reads and writes these globals where
    // expected. Until it succeeds every call below is a no-op.
    bool Attach(const OnlineLayout& layout);
    bool Attached() const { return m_request != nullptr; }

    // ZOnlineManager::m_eState, or 0 when not attached.
    int32_t State() const;
    // The request word (0 logout, 1 login, 2 disconnect, 3 offline), or -1.
    int32_t RequestWord() const;

    // What "Exit to start page" does: back to the logged-out title state.
    void Logout();
    // What pressing a key on the title screen does: start the login flow.
    void Login();

private:
    int32_t* m_request = nullptr;        // 0 logout, 1 login, 2 disconnect, 3 offline
    int32_t* m_loginReason = nullptr;    // set by the menus before each login request
    int32_t* m_state = nullptr;
};

} // namespace ghost

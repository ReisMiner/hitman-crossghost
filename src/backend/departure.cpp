#include "backend/departure.h"

#include "backend/server_switch.h"
#include "main_menu.h"

#include "Globals.h"
#include "Glacier/EUpdateMode.h"
#include "Glacier/SGameUpdateEvent.h"
#include "Glacier/ZDelegate.h"
#include "Glacier/ZGameLoopManager.h"

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace ghost::departure {
namespace {

constexpr int kFramePriority = 1;
constexpr EUpdateMode kFrameMode = EUpdateMode::eUpdateAlways;
// The longest the relogin may take. A logout the game did not act on is
// withdrawn earlier, by ServerSwitch's own logout timeout.
constexpr uint64_t kMaxMs = 30'000;

class Departure {
public:
    bool Begin(const OnlineSession& session, const MenuTemplateCache& menuCache);

private:
    void OnFrameUpdate(const SGameUpdateEvent&) {
        if (m_active.load(std::memory_order_acquire)) Tick();
    }
    void Tick();

    // Written by Begin while no departure is active, then used by the game
    // thread until it clears m_active.
    OnlineSession m_session;
    MenuTemplateCache m_menuCache;
    ServerSwitch m_switch;
    uint64_t m_deadline = 0;

    bool m_registered = false;           // SDK UI thread only
    std::atomic<bool> m_active{false};
    ZMemberDelegate<Departure, void(const SGameUpdateEvent&)> m_delegate{this, &Departure::OnFrameUpdate};
};

Departure g_departure;

bool Departure::Begin(const OnlineSession& session, const MenuTemplateCache& menuCache) {
    if (Globals::GameLoopManager == nullptr || !session.Attached()) return false;
    if (m_active.load(std::memory_order_acquire)) return false;

    m_session = session;
    m_menuCache = menuCache;
    m_switch = ServerSwitch();
    m_switch.Request();
    m_deadline = GetTickCount64() + kMaxMs;
    m_active.store(true, std::memory_order_release);
    // Never unregistered: the DLL stays loaded, and an idle update costs one load.
    if (!m_registered) {
        m_registered = true;
        Globals::GameLoopManager->RegisterFrameUpdate(m_delegate, kFramePriority, kFrameMode);
    }
    return true;
}

void Departure::Tick() {
    ServerSwitch::Frame frame;
    frame.onlineState = m_session.State();
    frame.onMainMenu = OnMainMenuScene();   // last value from main menu tracking
    frame.roomBusy = false;                 // the plugin closed its room
    frame.nowMs = GetTickCount64();
    switch (m_switch.Tick(frame)) {
        case ServerSwitch::Action::Logout:
            m_menuCache.Clear();   // IOI's menu layouts replace CrossGhost's
            m_session.Logout();
            break;
        case ServerSwitch::Action::Login:
            m_session.Login();
            break;
        case ServerSwitch::Action::ApplyBackend:
        case ServerSwitch::Action::None:
            break;
    }

    // A pending logout is never left behind: ServerSwitch withdraws it first.
    const bool timedOut = frame.nowMs > m_deadline && m_switch.phase() != ServerSwitch::Phase::LoggingOut;
    if (!m_switch.Active() || timedOut) m_active.store(false, std::memory_order_release);
}

} // namespace

bool Begin(const OnlineSession& session, const MenuTemplateCache& menuCache) {
    return g_departure.Begin(session, menuCache);
}

} // namespace ghost::departure

#pragma once

// Moves a running game to another backend without a restart, by taking the
// steps a player would take by hand: log out, then log in again. Pure logic,
// driven once per game frame by BackendController; the caller performs the
// returned action. No game or SDK dependency, so the sequence is unit-tested
// (tests/server_switch_test.cpp).
//
// The game itself reloads what depends on the profile: a login that returns a
// different profile (each server has its own) makes it show its "profile
// changed" message and return to the start page. Reloading the main menu
// scene from a frame update crashed the game (2026-11-08), so the switch
// leaves that to the game.

#include <cstdint>
#include <string>
#include <utility>

namespace ghost {

// ZOnlineManager::m_eState values (ZHMModSDK ZOnlineManager_EState) used here.
namespace online_state {
inline constexpr int32_t kUninitialized = 0;   // static storage, before the online manager starts
inline constexpr int32_t kTriggerFlow = 1;     // title screen: logged out, waiting for a login request
inline constexpr int32_t kOffline = 2;
inline constexpr int32_t kDisconnected = 4;
inline constexpr int32_t kConnected = 40;

// No session yet: the next login uses whatever backend is patched in.
constexpr bool LoggedOut(int32_t state) { return state == kUninitialized || state == kTriggerFlow; }
// A login (or a failed one) has finished, so the game can be sent through a new one.
constexpr bool Settled(int32_t state) { return state == kOffline || state == kDisconnected || state == kConnected; }
} // namespace online_state

class ServerSwitch {
public:
    enum class Action {
        None,
        ApplyBackend,   // point the backend patch at the target server
        Logout,         // online request 0, as the game's "Exit to start page"; the
                        // caller also empties the menu layout cache (menu_cache.h)
        Login,          // online request 1, as pressing a key on the title screen;
                        // also withdraws a logout the game did not act on
    };
    enum class Phase { Idle, WaitingForMenu, LoggingOut, LoggingIn, Done, Failed };

    struct Frame {
        int32_t onlineState = online_state::kUninitialized;
        bool onMainMenu = false;   // the main menu scene is loaded and playing
        bool roomBusy = false;     // a CrossGhost room is open
        uint64_t nowMs = 0;
    };

    static constexpr uint64_t kLogoutTimeoutMs = 15'000;
    static constexpr uint64_t kLoginTimeoutMs = 90'000;

    // Starts a switch to the current target. During a login the running switch
    // finishes first and the new one follows.
    void Request() {
        if (m_phase == Phase::LoggingOut || m_phase == Phase::LoggingIn) {
            m_again = true;
            return;
        }
        Begin();
    }

    Action Tick(const Frame& frame) {
        switch (m_phase) {
            case Phase::WaitingForMenu:
                // Nothing to log out of: patching is enough, anywhere.
                if (online_state::LoggedOut(frame.onlineState)) {
                    Finish(Phase::Done, "");
                    return Action::ApplyBackend;
                }
                if (!frame.onMainMenu) return Wait("Return to the main menu.");
                if (frame.roomBusy) return Wait("Close the room first.");
                if (!online_state::Settled(frame.onlineState)) return Wait("Waiting for the game to finish connecting.");
                m_phase = Phase::LoggingOut;
                m_logoutSent = false;
                m_reason = "Logging out.";
                return Action::ApplyBackend;

            case Phase::LoggingOut:
                if (!m_logoutSent) {
                    m_logoutSent = true;
                    m_deadline = frame.nowMs + kLogoutTimeoutMs;
                    return Action::Logout;
                }
                if (frame.onlineState == online_state::kTriggerFlow) {
                    m_phase = Phase::LoggingIn;
                    m_leftTitle = false;
                    m_deadline = frame.nowMs + kLoginTimeoutMs;
                    m_reason = "Logging in.";
                    return Action::Login;
                }
                // Withdraw the logout request so the game cannot act on it
                // later and leave the player logged out. While logged in or
                // offline a login request changes nothing until it is used.
                if (frame.nowMs > m_deadline) {
                    Finish(Phase::Failed, "The game did not log out.");
                    return Action::Login;
                }
                return Action::None;

            case Phase::LoggingIn:
                if (frame.onlineState != online_state::kTriggerFlow) m_leftTitle = true;
                if (frame.onlineState == online_state::kConnected) {
                    Finish(Phase::Done, "");
                    return Action::None;
                }
                if (m_leftTitle && frame.onlineState == online_state::kOffline) {
                    Finish(Phase::Failed, "Login failed; the game is offline. Use the game's menu to connect.");
                    return Action::None;
                }
                if (frame.nowMs > m_deadline) Finish(Phase::Failed, "Login timed out.");
                return Action::None;

            case Phase::Idle:
            case Phase::Done:
            case Phase::Failed:
                break;
        }
        return Action::None;
    }

    // The caller could not perform the action Tick returned.
    void Fail(std::string reason) { Finish(Phase::Failed, std::move(reason)); }

    Phase phase() const { return m_phase; }
    bool Active() const { return m_phase == Phase::WaitingForMenu || m_phase == Phase::LoggingOut || m_phase == Phase::LoggingIn; }
    // Why the switch is waiting, or why it failed.
    const std::string& Reason() const { return m_reason; }

private:
    void Begin() {
        m_phase = Phase::WaitingForMenu;
        m_again = false;
        m_reason = "Switching servers.";
    }

    void Finish(Phase phase, std::string reason) {
        m_phase = phase;
        m_reason = std::move(reason);
        if (m_again) Begin();
    }

    Action Wait(const char* reason) {
        m_reason = reason;
        return Action::None;
    }

    Phase m_phase = Phase::Idle;
    std::string m_reason;
    uint64_t m_deadline = 0;
    bool m_logoutSent = false;
    bool m_leftTitle = false;
    bool m_again = false;
};

} // namespace ghost

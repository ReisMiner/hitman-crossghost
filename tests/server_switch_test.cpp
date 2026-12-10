// ServerSwitch: the per-frame steps that move a running game to another
// backend (log out, log in).

#include "backend/server_switch.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using ghost::ServerSwitch;
using Action = ServerSwitch::Action;
using Phase = ServerSwitch::Phase;
namespace state = ghost::online_state;

void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Game {
    ServerSwitch machine;
    ServerSwitch::Frame frame{state::kConnected, true, false, 1000};

    Action Tick(uint64_t advanceMs = 16) {
        frame.nowMs += advanceMs;
        return machine.Tick(frame);
    }
};

// Logged in on the main menu: apply, log out, log in.
void LoggedInOnMenu() {
    Game game;
    Require(game.Tick() == Action::None, "idle switch acts");
    game.machine.Request();
    Require(game.machine.Active(), "request does not start");
    Require(game.Tick() == Action::ApplyBackend, "first step is not ApplyBackend");
    Require(game.Tick() == Action::Logout, "second step is not Logout");
    Require(game.Tick() == Action::None, "logs in before the game logged out");
    game.frame.onlineState = state::kTriggerFlow;
    Require(game.Tick() == Action::Login, "no Login after logout");
    Require(game.Tick() == Action::None, "repeats Login while the request is pending");
    game.frame.onlineState = 5;  // BeginConnectionFlow
    Require(game.Tick() == Action::None, "acts during the connection flow");
    game.frame.onlineState = state::kConnected;
    Require(game.Tick() == Action::None, "acts after login");
    Require(game.machine.phase() == Phase::Done, "not done after login");
    Require(game.Tick() == Action::None, "acts after done");
}

// Not logged in yet (title screen, or before the online manager starts):
// patching is enough, even outside the main menu or with a room open.
void LoggedOut() {
    for (int32_t online : {state::kUninitialized, state::kTriggerFlow}) {
        Game game;
        game.frame.onlineState = online;
        game.frame.onMainMenu = false;
        game.frame.roomBusy = true;
        game.machine.Request();
        Require(game.Tick() == Action::ApplyBackend, "logged-out switch does not apply");
        Require(game.machine.phase() == Phase::Done, "logged-out switch does not finish");
        Require(game.Tick() == Action::None, "logged-out switch logs out");
    }
}

// Waits for the main menu, a closed room and a settled login.
void WaitsForSafeMoment() {
    Game game;
    game.frame.onMainMenu = false;
    game.machine.Request();
    Require(game.Tick() == Action::None, "switches outside the main menu");
    Require(game.machine.Reason() == "Return to the main menu.", "wrong menu reason");
    game.frame.onMainMenu = true;
    game.frame.roomBusy = true;
    Require(game.Tick() == Action::None, "switches with a room open");
    Require(game.machine.Reason() == "Close the room first.", "wrong room reason");
    game.frame.roomBusy = false;
    game.frame.onlineState = 19;  // AuthenticateGameService
    Require(game.Tick() == Action::None, "switches during a login");
    game.frame.onlineState = state::kOffline;
    Require(game.Tick() == Action::ApplyBackend, "offline game is not switched");
}

void LoginFailsOffline() {
    Game game;
    game.machine.Request();
    game.Tick();  // ApplyBackend
    game.Tick();  // Logout
    game.frame.onlineState = state::kTriggerFlow;
    Require(game.Tick() == Action::Login, "no Login");
    game.frame.onlineState = state::kOffline;
    Require(game.Tick() == Action::None, "acts after a failed login");
    Require(game.machine.phase() == Phase::Failed, "failed login is not reported");
}

void Timeouts() {
    Game logout;
    logout.machine.Request();
    logout.Tick();  // ApplyBackend
    logout.Tick();  // Logout
    Require(logout.Tick(ServerSwitch::kLogoutTimeoutMs + 1) == Action::Login, "logout timeout keeps the request");
    Require(logout.machine.phase() == Phase::Failed, "logout timeout not reported");

    Game login;
    login.machine.Request();
    login.Tick();
    login.Tick();
    login.frame.onlineState = state::kTriggerFlow;
    login.Tick();  // Login
    login.frame.onlineState = state::kDisconnected;  // the game retries from here
    Require(login.Tick(1000) == Action::None, "gives up on a transient disconnect");
    Require(login.machine.Active(), "transient disconnect ends the switch");
    Require(login.Tick(ServerSwitch::kLoginTimeoutMs) == Action::None, "login timeout acts");
    Require(login.machine.phase() == Phase::Failed, "login timeout not reported");
}

// A second request during a login runs after it; one while waiting restarts.
void RequestDuringSwitch() {
    Game game;
    game.machine.Request();
    game.Tick();  // ApplyBackend
    game.Tick();  // Logout
    game.machine.Request();
    game.frame.onlineState = state::kTriggerFlow;
    Require(game.Tick() == Action::Login, "queued request interrupts the login");
    game.frame.onlineState = state::kConnected;
    Require(game.Tick() == Action::None, "login completion acts");
    Require(game.machine.phase() == Phase::WaitingForMenu, "queued request does not run");
    Require(game.Tick() == Action::ApplyBackend, "queued request does not apply");

    Game waiting;
    waiting.frame.onMainMenu = false;
    waiting.machine.Request();
    waiting.Tick();
    waiting.machine.Request();
    Require(waiting.machine.phase() == Phase::WaitingForMenu, "request while waiting changes phase");
}

void CallerFailure() {
    Game game;
    game.machine.Request();
    Require(game.Tick() == Action::ApplyBackend, "no ApplyBackend");
    game.machine.Fail("Backend patch signature mismatch");
    Require(game.machine.phase() == Phase::Failed, "Fail does not stop the switch");
    Require(game.Tick() == Action::None, "logs out after a failed patch");
}

} // namespace

int main() {
    try {
        LoggedInOnMenu();
        LoggedOut();
        WaitsForSafeMoment();
        LoginFailsOffline();
        Timeouts();
        RequestDuringSwitch();
        CallerFailure();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "server switch tests passed\n";
    return 0;
}

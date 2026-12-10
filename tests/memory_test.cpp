// PointerHook and IsReadable (common/memory.h).

#include "common/memory.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

int Original() { return 1; }
int Detour() { return 2; }
int OtherDetour() { return 3; }
using Fn = int (*)();

// A function pointer table, like a vtable slot or an import entry.
void* g_table[2] = {reinterpret_cast<void*>(&Original), nullptr};

int CallEntry() { return reinterpret_cast<Fn>(g_table[0])(); }

void InstallAndRestore() {
    ghost::PointerHook hook;
    Require(hook.Install(&g_table[0], reinterpret_cast<void*>(&Detour), reinterpret_cast<void*>(&Original)),
        "install failed");
    Require(hook.Installed() && CallEntry() == 2, "detour not installed");
    Require(hook.Original<Fn>()() == 1, "original not kept");
    hook.Restore();
    Require(!hook.Installed() && CallEntry() == 1, "entry not restored");
    // A detour another thread entered before the restore still calls this
    // (Steam crash 2026-12-10: the game thread called address 0).
    Require(hook.Original<Fn>() == &Original, "original cleared by restore");
    // Enabling CrossGhost again installs the same hook object again.
    Require(hook.Install(&g_table[0], reinterpret_cast<void*>(&Detour), reinterpret_cast<void*>(&Original)),
        "reinstall failed");
    Require(CallEntry() == 2 && hook.Original<Fn>()() == 1, "reinstall broken");
    hook.Restore();
}

void ExpectedMismatch() {
    ghost::PointerHook hook;
    Require(!hook.Install(&g_table[0], reinterpret_cast<void*>(&Detour), reinterpret_cast<void*>(&OtherDetour)),
        "installed over an unexpected function");
    Require(!hook.Installed() && CallEntry() == 1, "entry changed on mismatch");
}

// Another hook installed after ours is not overwritten on restore.
void ChainedHookLeftAlone() {
    ghost::PointerHook ours;
    Require(ours.Install(&g_table[0], reinterpret_cast<void*>(&Detour)), "install failed");
    g_table[0] = reinterpret_cast<void*>(&OtherDetour);
    ours.Restore();
    Require(CallEntry() == 3, "restore overwrote another hook");
    g_table[0] = reinterpret_cast<void*>(&Original);
}

void Readability() {
    int value = 0;
    Require(ghost::IsReadable(&value, sizeof(value)), "stack memory not readable");
    Require(!ghost::IsReadable(nullptr, 8), "null readable");
    // A failed request on Steam passed -1 as the status information.
    Require(!ghost::IsReadable(reinterpret_cast<void*>(~uintptr_t{0}), 16), "address -1 readable");
    Require(!ghost::IsReadable(reinterpret_cast<void*>(uintptr_t{0x10}), 8), "low address readable");
}

} // namespace

int main() {
    try {
        InstallAndRestore();
        ExpectedMismatch();
        ChainedHookLeftAlone();
        Readability();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
    std::cout << "memory tests passed\n";
    return 0;
}

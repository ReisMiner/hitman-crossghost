#include "backend/online_session.h"

#include "common/memory.h"

#include <atomic>
#include <cstring>
#include <initializer_list>

namespace ghost {
namespace {

// The instruction at rva + start begins with `opcode` and its rel32 at
// rva + relOffset (ending at rva + end) points at `target`.
bool EncodesTarget(uintptr_t rva, size_t start, std::initializer_list<uint8_t> opcode, size_t relOffset,
    size_t end, uintptr_t target) {
    const auto* code = GameAddress<uint8_t>(rva);
    if (!IsReadable(code, end)) return false;
    if (std::memcmp(code + start, std::data(opcode), opcode.size()) != 0) return false;
    int32_t rel = 0;
    std::memcpy(&rel, code + relOffset, sizeof(rel));
    return rva + end + rel == target;
}

bool Verify(const OnlineLayout& l) {
    return EncodesTarget(l.triggerFlowUpdate, 0, {0x8b, 0x15}, 2, 6, l.request) &&
        EncodesTarget(l.disconnectedCheck, 13, {0x83, 0x3d}, 15, 20, l.request) &&
        EncodesTarget(l.disconnectedCheck, 22, {0x83, 0x3d}, 24, 29, l.state) &&
        EncodesTarget(l.login, 4, {0x89, 0x05}, 6, 10, l.loginReason) &&
        EncodesTarget(l.login, 10, {0xc7, 0x05}, 12, 20, l.request);
}

// The game reads and writes these as plain ints from its own threads.
void Store(int32_t* address, int32_t value) { std::atomic_ref<int32_t>(*address).store(value, std::memory_order_release); }

} // namespace

bool OnlineSession::Attach(const OnlineLayout& layout) {
    if (Attached()) return true;
    if (!Verify(layout)) return false;
    m_loginReason = GameAddress<int32_t>(layout.loginReason);
    m_state = GameAddress<int32_t>(layout.state);
    m_request = GameAddress<int32_t>(layout.request);
    return true;
}

int32_t OnlineSession::State() const {
    if (!Attached()) return 0;
    return std::atomic_ref<int32_t>(*m_state).load(std::memory_order_acquire);
}

int32_t OnlineSession::RequestWord() const {
    if (!Attached()) return -1;
    return std::atomic_ref<int32_t>(*m_request).load(std::memory_order_acquire);
}

void OnlineSession::Logout() {
    if (Attached()) Store(m_request, 0);
}

void OnlineSession::Login() {
    if (!Attached()) return;
    Store(m_loginReason, 0);   // a plain login, as from the title screen
    Store(m_request, 1);
}

} // namespace ghost

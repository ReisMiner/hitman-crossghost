#pragma once

// The native lobby state machine (ZLobbyIdle, ZLobbyCreateLocalHost,
// ZLobbyConnected, ...) of both builds. Field offsets come from each
// storefront's offset header.

#include "common/memory.h"

#include <cstdint>

namespace ghost::lobby {

// Values of the lobby request field read by ZLobbyIdle's update.
enum Request : int {
    kLeave = 1,
    kCreate = 2,      // platform lobby (EOS/Steam); cannot cross storefronts
    kLocalHost = 3,   // plain RakNet lobby; what cross-store hosting uses
    kJoin = 4,
};

// Field offsets, from the storefront Offsets (lobbyContext, lobbyRequest, lobbyDataDelegates).
struct Fields {
    size_t context;         // lobby state: shared lobby context
    size_t request;         // context: pending request (int)
    size_t dataDelegates;   // context: delegate list called on lobby-data writes
};

// Every lobby state keeps a pointer to the shared lobby context.
inline void* Context(const Fields& fields, void* state) {
    return state != nullptr ? ReadPointer(FieldPointer<void>(state, fields.context)) : nullptr;
}

// The pending request field; nullptr when unreadable.
inline int* RequestField(const Fields& fields, void* state) {
    void* context = Context(fields, state);
    if (context == nullptr) return nullptr;
    int* field = FieldPointer<int>(context, fields.request);
    return IsReadable(field, sizeof(int)) ? field : nullptr;
}

inline int ReadRequest(const Fields& fields, void* state) {
    const int* field = RequestField(fields, state);
    return field != nullptr ? *field : -1;
}

// Native delegate record passed to the engine's delegate add/remove functions:
// {free function, this-adjustment, member function, bound object}.
struct Delegate {
    uintptr_t function;
    uintptr_t adjustment;
    uintptr_t method;
    uintptr_t self;
};

using DelegateListFn = void*(__fastcall*)(void* list, Delegate* delegate);

} // namespace ghost::lobby

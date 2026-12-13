#pragma once

#include "net/lobby_metadata.h"

#include <cstdint>
#include <string_view>

namespace ghost {

// Steam hosts may publish a preset without ContractId. The Epic join routine
// needs ContractId; these single-map presets match the CrossGhost server's H3 menu data.
// Never replace a contract already chosen by the host (including Random Map).
inline void FillContractFromPreset(metadata::Fields& fields) {
    const auto contract = fields.find("ContractId");
    if (contract != fields.end() && !contract->second.empty()) return;
    const auto preset = fields.find("PresetId");
    if (preset == fields.end()) return;

    struct Map { std::string_view preset, contract; };
    // Game destination order. Creator maps use preset ID == contract ID.
    static constexpr Map maps[] = {
        {"566ec2b6-27d4-4ade-b38e-7a63877724aa", "566ec2b6-27d4-4ade-b38e-7a63877724aa"}, // ICA Facility
        {"59d1caab-2056-4f4b-a921-9958ef0a88eb", "59d1caab-2056-4f4b-a921-9958ef0a88eb"}, // Paris
        {"457f18d3-0075-4a3c-aab0-bded15748138", "457f18d3-0075-4a3c-aab0-bded15748138"}, // Sapienza
        {"bc3b7358-7226-4061-860f-5896e4b2906c", "bc3b7358-7226-4061-860f-5896e4b2906c"}, // Marrakesh
        {"a13c32cc-d337-4b1e-a996-412469c01695", "a13c32cc-d337-4b1e-a996-412469c01695"}, // Bangkok
        {"581504c1-6336-4f9c-b53f-16a6436e199a", "581504c1-6336-4f9c-b53f-16a6436e199a"}, // Colorado
        {"006117fc-4c7b-4053-9a43-410a9fa7f7f1", "006117fc-4c7b-4053-9a43-410a9fa7f7f1"}, // Hokkaido
        {"8fcf8f5d-0fe9-47d7-bff3-d747d0cd1e89", "8fcf8f5d-0fe9-47d7-bff3-d747d0cd1e89"}, // Hawke's Bay
        {"d72d7cc9-ee26-4c7d-857a-75abdc9ccb61", "c854d9c7-8991-42db-a2e4-3cf93e645e81"}, // Miami
        {"f5d7c89d-1428-42b2-b3cb-acaa036e246d", "d5ad70f4-7dbb-4b2b-b183-061778a51468"}, // Santa Fortuna
        {"d5ad70f4-7dbb-4b2b-b183-061778a51468", "d5ad70f4-7dbb-4b2b-b183-061778a51468"}, // legacy alias
        {"611afe7f-e150-4098-9858-db16ec2a125f", "611afe7f-e150-4098-9858-db16ec2a125f"}, // Mumbai
        {"38d4803c-2622-47ba-8e57-a3d3fb10e025", "38d4803c-2622-47ba-8e57-a3d3fb10e025"}, // Whittleton Creek
        {"a608f1e4-4e4e-4ac0-a57d-b14b4bf69e7f", "a608f1e4-4e4e-4ac0-a57d-b14b4bf69e7f"}, // Ambrose Island
        {"c4a70bbe-7f67-43ea-9e9d-b3184a61b8a5", "c4a70bbe-7f67-43ea-9e9d-b3184a61b8a5"}, // Isle of Sgail
        {"5352638d-41e4-4761-845b-5a963c172af2", "5352638d-41e4-4761-845b-5a963c172af2"}, // New York
        {"5e895adf-9879-44d9-b43f-13bb24e897bc", "5e895adf-9879-44d9-b43f-13bb24e897bc"}, // Haven Island
        {"30eaeec0-11cb-4178-8bc8-40da3568fafc", "30eaeec0-11cb-4178-8bc8-40da3568fafc"}, // Dubai
        {"9b7d0445-4e4a-4534-b788-8365ac616976", "9b7d0445-4e4a-4534-b788-8365ac616976"}, // Dartmoor
        {"5f0cc0b6-9dfa-4ad9-9f27-01d68e083516", "5f0cc0b6-9dfa-4ad9-9f27-01d68e083516"}, // Berlin
        {"cddcc656-3a85-4d60-b8b5-1e0dd55fcfb2", "cddcc656-3a85-4d60-b8b5-1e0dd55fcfb2"}, // Chongqing
        {"336c4701-f6c8-4161-aebb-3de84c6eb696", "336c4701-f6c8-4161-aebb-3de84c6eb696"}, // Mendoza
    };
    for (const auto& map : maps) {
        if (preset->second == map.preset) {
            fields["ContractId"] = map.contract;
            return;
        }
    }
}

// The Steam DLC that unlocks a room's map; app 0 when the map needs none or is
// unknown. A contract names its location in Metadata.Entitlements on the
// CrossGhost server, and the game unlocks each location with one Steam app
// (HITMAN3.exe 3.300, ZPackageManagerSteam). Free accounts (the free starter
// pack) keep the ICA Facility, Sapienza, Hawke's Bay, Miami and Santa Fortuna in
// Ghost Mode, so those maps need none. Their server contracts list no
// entitlements, so the game shows them as available and the Epic check skips them.
struct SteamDlc {
    uint32_t app = 0;
    std::string_view name;
};

inline SteamDlc SteamDlcForMap(const metadata::Fields& fields) {
    metadata::Fields resolved = fields;
    FillContractFromPreset(resolved);  // keeps a contract the host chose
    const auto contract = resolved.find("ContractId");
    if (contract == resolved.end()) return {};

    constexpr std::string_view h1 = "the HITMAN 1 Access Pass";
    constexpr std::string_view h2 = "the HITMAN 2 Access Pass";
    constexpr std::string_view h2Expansion = "the HITMAN 2 Expansion Access Pass";
    struct Map { std::string_view contract; SteamDlc dlc; };
    static constexpr Map maps[] = {
        {"59d1caab-2056-4f4b-a921-9958ef0a88eb", {1843460, h1}}, // Paris
        {"bc3b7358-7226-4061-860f-5896e4b2906c", {1843460, h1}}, // Marrakesh
        {"a13c32cc-d337-4b1e-a996-412469c01695", {1843460, h1}}, // Bangkok
        {"581504c1-6336-4f9c-b53f-16a6436e199a", {1843460, h1}}, // Colorado
        {"006117fc-4c7b-4053-9a43-410a9fa7f7f1", {1843460, h1}}, // Hokkaido
        {"611afe7f-e150-4098-9858-db16ec2a125f", {1829592, h2}}, // Mumbai
        {"38d4803c-2622-47ba-8e57-a3d3fb10e025", {1829592, h2}}, // Whittleton Creek
        {"c4a70bbe-7f67-43ea-9e9d-b3184a61b8a5", {1829592, h2}}, // Isle of Sgail
        {"5352638d-41e4-4761-845b-5a963c172af2", {1829590, h2Expansion}}, // New York
        {"5e895adf-9879-44d9-b43f-13bb24e897bc", {1829590, h2Expansion}}, // Haven Island
        {"30eaeec0-11cb-4178-8bc8-40da3568fafc", {1829605, "HITMAN 3 - Dubai"}}, // Dubai
        {"a608f1e4-4e4e-4ac0-a57d-b14b4bf69e7f", {1829605, "HITMAN 3 - Dubai"}}, // Ambrose Island
        {"9b7d0445-4e4a-4534-b788-8365ac616976", {1829604, "HITMAN 3 - Dartmoor"}}, // Dartmoor
        {"5f0cc0b6-9dfa-4ad9-9f27-01d68e083516", {1829603, "HITMAN 3 - Berlin"}}, // Berlin
        {"cddcc656-3a85-4d60-b8b5-1e0dd55fcfb2", {1829602, "HITMAN 3 - Chongqing"}}, // Chongqing
        {"336c4701-f6c8-4161-aebb-3de84c6eb696", {1829601, "HITMAN 3 - Mendoza"}}, // Mendoza
    };
    for (const auto& map : maps) {
        if (contract->second == map.contract) return map.dlc;
    }
    return {};
}

} // namespace ghost

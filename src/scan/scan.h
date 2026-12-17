#pragma once

// The offset scanner: finds every address CrossGhost uses in a HITMAN3.exe
// that is not in the known-builds tables (epic_offsets.h, steam_offsets.h).
// A scan succeeds only if every field was found and passed its checks;
// otherwise CrossGhost stays off, as it did for unknown builds before.

#include "epic/epic_offsets.h"
#include "scan/pe_image.h"
#include "steam/steam_offsets.h"

#include <string>
#include <vector>

namespace ghost::scan {

template <typename Offsets>
struct ScanResult {
    Offsets offsets{};
    std::vector<std::string> errors;   // empty: every field was found and checked

    bool Ok() const { return errors.empty(); }
};

// `carried` supplies the few Epic fields no signature finds (RakNet and
// replica internals, uiContextSize): the newest known build's values.
ScanResult<epic::Offsets> ScanEpic(const PeImage& image, const epic::Offsets& carried);
ScanResult<steam::Offsets> ScanSteam(const PeImage& image);

} // namespace ghost::scan

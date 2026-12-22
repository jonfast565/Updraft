#pragma once
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/sealed/SealedBox.h"
#include "updraft/sealed_script/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::sealed_script {

// One piece of a script's output on its way to whoever signed the script: signed by the machine for its place (command,
// machine, number), then sealed. The server can hold pieces back, but not read, change, swap or invent them.
class UPDRAFT_SEALED_SCRIPT_EXPORT SealedOutput {
public:
    static constexpr const char *kStream = "sealed";                // the stream name the server sees
    static constexpr const char *kEnd = "end";                      // the last piece: how the script ended, as JSON
    static constexpr std::size_t kChunkBytes = 12 * 1024;           // text in one piece: sealed and in base64 it stays under the server's 20 KiB
    static constexpr int kMaxKib = 2900;                            // likewise all of it under the server's 4 MiB

    struct Place {
        std::string command, machine;
        std::int64_t seq = 0;
    };
    struct Piece {
        std::string stream, data;       // out | err | end
        std::string signature, signedText;
        bool from(const std::string &identity) const;   // the machine with this identity made it, for this place
    };

    // Base64; "" on error.
    static std::string seal(const Place &at, std::string_view stream, std::string_view data, const std::string &sealTo, const fleet::MachineKey &machine);
    static std::optional<Piece> open(const Place &at, std::string_view base64, const sealed::SealedBox::Keys &mine);

private:
    static std::string statement(const Place &at, std::string_view content);
};

} // namespace updraft::sealed_script

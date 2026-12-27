// +--------------------------------------------------------------------------------------------------+
// | File:        SealedOutput.h                                                                      |
// | Description: One piece of a script's output on its way to whoever signed the script: signed by   |
// |              the machine for its place (command, machine, number), then sealed to them.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/SealedLetter.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// One piece of a script's output on its way to whoever signed the script: signed by the machine for its place (command,
// machine, number), then sealed to them. The server can hold pieces back, but not read, change, swap or invent them.
class UPDRAFT_MODEL_EXPORT SealedOutput
{
public:
    static constexpr const char* kStream = "sealed"; // the stream name the server sees
    static constexpr const char* kEnd = "end";       // the last piece: how the script ended, as JSON
    static constexpr std::size_t kChunkBytes =
        12 * 1024;                       // text in one piece: sealed and in base64 it stays under the server's 20 KiB
    static constexpr int kMaxKib = 2900; // likewise all of it under the server's 4 MiB

    struct Place
    {
        std::string command;
        std::string machine;
        std::int64_t seq = 0;
    };

    struct UPDRAFT_MODEL_EXPORT Piece
    {
        // out | err | end
        std::string stream;
        std::string data;
        std::string signature;
        std::string signedText;
        bool from(const std::vector<std::string>& machineKeys)
            const; // the machine with one of these keys made it, for this place
    };

    using Sign = std::function<std::string(std::string_view text)>; // with the machine's key, as DocumentKind::Output

    // Base64; "" on error. `readers`: the keys of those who signed the command. `seed`: SealedLetter::random() or, on
    // old systems, workedOut().
    static std::string seal(const Place& at, std::string_view stream, std::string_view data,
                            const std::vector<std::string>& readers, const Sign& sign, const SealedLetter::Seed& seed);
    // `mine`: it was sealed to this key, whether or not it opens.
    static std::optional<Piece> open(const Place& at, std::string_view base64, std::string_view mySecret,
                                     bool* mine = nullptr);
    static std::string about(const Place& at);
};

} // namespace updraft

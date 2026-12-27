// +--------------------------------------------------------------------------------------------------+
// | File:        MachineProof.h                                                                      |
// | Description: Who sends a request: each one is signed with the machine's key, over all that       |
// |              matters in it.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// Who sends a request: each one is signed with the machine's key, over all that matters in it. In place of a password
// every machine shares.
//
//   Authorization: Updraft-Machine <machine>.<run>.<counter>.<signature, base64url>
//
// `counter` only rises, so nothing can be sent twice. `run` is new at each start of the program: two copies of one
// machine take turns with theirs, and are found out by that. `realm` names the server, so what one was sent is of no
// use at another.
class UPDRAFT_MODEL_EXPORT MachineProof
{
public:
    struct Request
    {
        std::string_view method;
        std::string_view path;
        std::string_view body;
    }; // path: from "/v1/" on counts, so a proxy may put something before it

    std::string machine;
    std::string run;
    std::int64_t counter = 0;

    std::string header(const Request& r, std::string_view realm,
                       std::string_view secretKey) const; // "" when the key is not whole
    static std::optional<MachineProof> parse(std::string_view header);
    bool by(std::string_view publicKey, const Request& r, std::string_view realm) const;
    static bool validRun(std::string_view run); // 16 lower-case hex digits

private:
    static std::string_view shared(std::string_view path);

    std::string signedText(const Request& r, std::string_view realm) const;
    std::string m_signature;
};

} // namespace updraft

// +--------------------------------------------------------------------------------------------------+
// | File:        SealedPost.h                                                                        |
// | Description: A request and its answer for systems without TLS and without random numbers         |
// |              (Windows 3.1 to 8.1, System 6 to Mac OS 9, old Mac OS X), over plain HTTP.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// A request and its answer for systems without TLS and without random numbers (Windows 3.1 to 8.1, System 6 to Mac OS
// 9, old Mac OS X), over plain HTTP. Both ends know each other's Ed25519 key: the machine has the server's from the
// trust file, the server has the machine's from its joining, or takes it from the request that joins. Only these two
// can read it or have written it.
//
//   POST /v1/old {"format": 1, "from": "<machine's key>", "to": "<server's key>", "box": "..."}   -> {"format": 1,
//   "box": "..."}
//
// The nonce is made from the message, so no random numbers are needed: only the same message twice looks the same, and
// a request holds a counter that never does (MachineProof). The answer's key is made for that one request, so an old
// answer opens nowhere. Who has one of the two private keys can read what was recorded before: there is no key for each
// conversation.
class UPDRAFT_MODEL_EXPORT SealedPost
{
public:
    static constexpr const char* kPath = "/v1/old";
    static constexpr std::size_t kMaxBytes = 768 * 1024;

    struct Request
    {
        std::string path;
        std::string authorization;
        std::string body;
    }; // as over HTTPS: "/v1/report", the MachineProof, JSON

    struct Sent
    {
        std::string text;
        std::string answerKey;
    };

    static std::optional<Sent> seal(const Request& r, std::string_view mySecret, std::string_view theirKey);
    // The same for who keeps Crypto::agree() of the two keys, which is always the same and takes an old computer longer
    // than all the rest.
    static std::optional<Sent> seal(const Request& r, std::string_view myKey, std::string_view theirKey,
                                    std::string_view shared);

    // `random`: new random bytes from the server, for the machine's next key. `run`: MachineProof::run of its next
    // request, "" = as before.
    struct Answer
    {
        int status = 0;
        base::Json body;
        std::string random;
        std::string run;
    };

    static std::optional<Answer> openAnswer(std::string_view text, std::string_view answerKey, std::string* why);

    // The server's side. `shared`: Crypto::agree() of its secret key with `from`.
    struct Envelope
    {
        std::string from;
        std::string to;
        std::string box;
    };

    static std::optional<Envelope> parse(std::string_view text, std::string* why);
    static std::optional<Request> open(const Envelope& e, std::string_view shared, std::string* answerKey);
    static std::string answer(const Answer& a, std::string_view answerKey);

private:
    static std::string askKey(std::string_view shared);
    static std::string answerKeyFor(std::string_view box, std::string_view shared);
};

} // namespace updraft

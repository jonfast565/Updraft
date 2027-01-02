// +--------------------------------------------------------------------------------------------------+
// | File:        LineProof.h                                                                         |
// | Description: What goes over the line an old client keeps open for a session, which is not        |
// |              encrypted itself: messages that are sealed end to end, and every few seconds a      |
// |              proof that whoever holds this end still is who opened it.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft
{

// What goes over the line an old client keeps open for a session, which is not encrypted itself: messages that are
// sealed end to end, and every few seconds a proof that whoever holds this end still is who opened it. Each proof
// counts the messages and bytes before it, so one that was slipped in, taken out or cut on the way shows. A wrong one
// ends the line, and so does one that is missing for too long.
class UPDRAFT_MODEL_EXPORT LineProof
{
public:
    static constexpr int kEvery = 5000;    // milliseconds: the machine sends one, and the server answers with its own
    static constexpr int kMissing = 20000; // then the line is cut
    static constexpr const char* kHeader = "X-Updraft-Sealed"; // of the request that opens it: a SealedPost, in base64

    enum class End
    {
        Machine,
        Server
    };

    enum class Got
    {
        Message,
        Proof,
        Wrong
    };

    // `shared`: Crypto::agree() of the two ends' keys. `opening`: the sealed request that opened this line, which has a
    // number that never comes again, so nothing of an earlier line counts here.
    LineProof(std::string_view shared, std::string_view opening, End me);

    std::string message(std::string_view m); // as it goes over the line
    std::string proof();                     // the next of this end
    Got take(std::string_view frame);        // the next from the other end

    static std::string_view within(std::string_view frame) { return frame.substr(1); } // the message of a frame

private:
    struct UPDRAFT_MODEL_EXPORT Way
    {
        const char* name;
        std::uint64_t proofs = 0;
        std::uint64_t messages = 0;
        std::uint64_t bytes = 0;
        void count(std::size_t size);
    };

    std::string next(Way& way) const;

    std::string m_key;
    Way m_out;
    Way m_in;
};

} // namespace updraft

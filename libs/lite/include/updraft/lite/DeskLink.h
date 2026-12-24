#pragma once
#include "updraft/base/Json.h"
#include "updraft/lite/Export.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace updraft::lite {

// A session's sealed messages, by long polling (live::Parcel): one request at a time, which hands over what this side has and brings
// what the other has, or comes back after a moment. What got lost on the way is sent again and taken once.
class UPDRAFT_LITE_EXPORT DeskLink {
public:
    // One request to the relay: "" and its answer's status and body, or why there was none.
    using Post = std::function<std::string(const base::Json &body, int *status, base::Json *answer)>;
    // `link`: 32 hex digits, which attempts are this side's.
    DeskLink(Post post, std::string link, std::string ticket) : m_post(std::move(post)), m_link(std::move(link)), m_ticket(std::move(ticket)) {}

    void send(std::string message);
    std::size_t waiting() const { return m_bytes; }        // of what the relay did not take yet
    enum class Turn { Fine, Failed, Over };                // Failed: no answer; it may come next time. Over: the relay has no place for it
    Turn turn(int holdMilliseconds, std::vector<std::string> *in);
    void goodbye();                                        // the last messages, and that it leaves: one attempt, and another

private:
    static constexpr std::size_t kMost = 128 * 1024;       // in one request, unless one message is larger
    base::Json body(int hold, bool bye) const;
    static bool final(int status) { return status == 400 || status == 401 || status == 403 || status == 404 || status == 406 || status == 409; }

    Post m_post;
    std::string m_link, m_ticket;
    std::deque<std::string> m_out;                         // the first is number m_sent
    std::uint64_t m_sent = 0, m_got = 0;
    std::size_t m_bytes = 0;
};

} // namespace updraft::lite

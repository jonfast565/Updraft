// +--------------------------------------------------------------------------------------------------+
// | File:        Requests.h                                                                          |
// | Description: Long polling: one request at a time, which hands over what this side has and brings |
// |              what the other has, or comes back after a moment.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Carrier.h"
#include "LinkMessages.h"
#include "updraft/legacy/DeskLink.h"

namespace updraft::legacy
{

// Long polling: one request at a time, which hands over what this side has and brings what the other has, or comes
// back after a moment. It works wherever a report gets through.
class Requests final : public Carrier
{
public:
    Requests(LinkMessages& messages, DeskLink::Post post, std::string link, std::string ticket)
        : m_messages(messages),
          m_post(std::move(post)),
          m_link(std::move(link)),
          m_ticket(std::move(ticket))
    {}

    bool usable() const override { return true; }

    bool stays() const override { return false; }

    Turn turn(int hold, std::vector<std::string>* in) override;

    std::size_t most() const override { return m_most; }

    // On a slow computer every byte is encrypted for a long time, and the other side takes silence for the end.
    void took(std::uint64_t milliseconds) override;
    bool goodbye() override;

private:
    static constexpr std::size_t kLeast = 4 * 1024;
    static constexpr std::size_t kFirst = 8 * 1024;
    static constexpr std::size_t kMost = 128 * 1024;
    static constexpr std::uint64_t kQuick = 1500;
    static constexpr std::uint64_t kSlow = 3000;

    base::Json body(int hold, bool bye) const;

    static bool final(int status)
    {
        return status == 400 || status == 401 || status == 403 || status == 404 || status == 406 || status == 409;
    }

    LinkMessages& m_messages;
    DeskLink::Post m_post;
    std::string m_link;
    std::string m_ticket;
    std::size_t m_most = kFirst;
};

} // namespace updraft::legacy

#include "updraft/model/LineProof.h"

#include "updraft/base/Crypto.h"

namespace updraft
{

namespace
{

constexpr char kMessage = 'm';
constexpr char kProof = 'p';
constexpr const char* kMachine = "machine";
constexpr const char* kServer = "server";

}

LineProof::LineProof(std::string_view shared, std::string_view opening, End me)
    : m_key(base::Crypto::hmacSha256("updraft old line " + std::string(opening), shared)),
      m_out{ me == End::Machine ? kMachine : kServer },
      m_in{ me == End::Machine ? kServer : kMachine }
{}

void LineProof::Way::count(std::size_t size)
{
    ++messages;
    bytes += size;
}

std::string LineProof::next(Way& way) const
{
    return base::Crypto::hmacSha256(std::string(way.name) + " " + std::to_string(++way.proofs) + " " +
                                        std::to_string(way.messages) + " " + std::to_string(way.bytes),
                                    m_key);
}

std::string LineProof::message(std::string_view m)
{
    m_out.count(m.size());
    return std::string(1, kMessage).append(m);
}

std::string LineProof::proof()
{
    return std::string(1, kProof) + next(m_out);
}

LineProof::Got LineProof::take(std::string_view frame)
{
    if (!frame.empty() && frame.front() == kMessage)
    {
        m_in.count(frame.size() - 1);
        return Got::Message;
    }

    if (frame.empty() || frame.front() != kProof)
    {
        return Got::Wrong;
    }

    // Each is used once, so it tells nobody anything when the comparison ends early.
    return frame.substr(1) == next(m_in) ? Got::Proof : Got::Wrong;
}

} // namespace updraft

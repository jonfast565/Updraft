#include "updraft/legacy/KeeperMark.h"

#include "updraft/legacy/Files.h"
#include "updraft/legacy/Host.h"

namespace updraft::legacy
{

namespace
{

constexpr const char* kRuns = "runs";
constexpr const char* kReplacing = "replacing";
constexpr const char* kFell = "fell: ";
constexpr const char* kAfter = "runs after: ";

} // namespace

KeeperMark::KeeperMark(Host& host, const std::string& folder)
    : m_host(host),
      m_file(host.paths().join(folder, "running.txt"))
{}

void KeeperMark::runs() const
{
    const std::string why = whyItFell();

    write(why.empty() ? kRuns : (kAfter + why).substr(0, kMost));
}

void KeeperMark::replacing() const
{
    write(kReplacing);
}

void KeeperMark::quit() const
{
    m_host.remove(m_file);
}

void KeeperMark::fell(const std::string& why) const
{
    write((kFell + why).substr(0, kMost));
}

// Whatever else it says, somebody wrote it who did not quit.
Keeper::Mark KeeperMark::read() const
{
    const std::string now = text();

    if (now.empty())
    {
        return Keeper::Mark::None;
    }

    return now == kReplacing ? Keeper::Mark::Replacing : Keeper::Mark::Runs;
}

std::string KeeperMark::whyItFell() const
{
    const std::string now = text();
    for (const std::string_view before : { std::string_view(kFell), std::string_view(kAfter) })
    {
        if (now.starts_with(before))
        {
            return now.substr(before.size());
        }
    }

    return {};
}

void KeeperMark::write(const std::string& text) const
{
    std::string why;

    Files::write(m_host, m_file, text, &why); // a full disk is no reason not to start
}

std::string KeeperMark::text() const
{
    std::string why;

    return Files::read(m_host, m_file, kMost, &why).value_or("");
}

} // namespace updraft::legacy

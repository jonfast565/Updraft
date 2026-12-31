#include "OwnSession.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <cstdlib>

namespace updraft::fleet_setup
{

std::string OwnSession::problem() const
{
    if (home().empty())
    {
        return "This account has no home folder.";
    }

    if (base::Fs::existsAny(file()))
    {
        return "A fleet server is set up on this computer already.";
    }

    return missing();
}

std::string OwnSession::replace(const Spec& s)
{
    const std::string why = write(s);

    return why.empty() ? again() : why;
}

std::string OwnSession::start(const Spec& s)
{
    std::string why = write(s);

    if (!why.empty())
    {
        return why;
    }

    why = begin();

    if (!why.empty())
    {
        stop();
    }

    return why;
}

std::string OwnSession::home()
{
    const char* h = std::getenv("HOME");

    return h ? h : "";
}

std::string OwnSession::write(const Spec& s) const
{
    const std::string text = unit(s);
    std::string why;

    if (text.empty())
    {
        return "The server's path can't be used here.";
    }

    const bool written = base::Fs::makeDirs(base::Fs::utf8(base::Fs::path(file()).parent_path()), &why) &&
                         base::Fs::writeFileAtomic(file(), text, base::Fs::Access::KeepOrShared, &why);

    return written ? std::string() : why;
}

std::string OwnSession::run(const std::string& tool, const std::vector<std::string>& args)
{
    base::Process::Options o;
    o.timeoutMs = 20000;
    const auto result = base::Process::run(tool, args, o);

    if (result.ok())
    {
        return {};
    }

    const std::string said = base::Text::trimmed(result.output);

    return said.empty() ? (result.error.empty() ? "The system did not start it." : result.error) : said;
}

} // namespace updraft::fleet_setup

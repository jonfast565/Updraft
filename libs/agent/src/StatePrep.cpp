#include "updraft/agent/StatePrep.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"

#include <filesystem>

namespace updraft::agent
{

using base::Fs;
using base::TrustedPath;
namespace fs = std::filesystem;

std::string StatePrep::normalize(const std::string& p)
{
#ifdef _WIN32
    return Fs::cleanPath(p);
#else
    return Fs::cleanPath(
        base::Text::replaceAll(p, "\\", "/")); // the Windows installer script also runs (in tests) on POSIX
#endif
}

// yyyyMMddHHmmsszzz in UTC
std::string StatePrep::stamp()
{
    std::string text;

    for (const char c : base::Time::toIso(base::Time::now(), true))
    {
        if (c >= '0' && c <= '9')
        {
            text += c;
        }
    }

    return text;
}

bool StatePrep::moveAside(const std::string& path, const std::string& destDir, std::vector<std::string>* done,
                          std::string* err)
{
    const std::string name = Fs::utf8(Fs::path(path).filename());
    const std::string target = (destDir.empty() ? path : destDir + '/' + name) + ".untrusted-" + stamp();

    std::error_code ec;
    if (Fs::existsAny(target) || (fs::rename(Fs::path(path), Fs::path(target), ec), ec))
    {
        *err = "cannot move the untrusted " + path + " aside";

        return false;
    }

    done->push_back("moved untrusted " + path + " to " + target);
    return true;
}

// After the restriction (which on Windows also re-applies inheritance to the children), every entry that is not
// trusted goes to a quarantine directory beside `dir`. Links are not followed.
bool StatePrep::quarantineContents(const std::string& dir, std::vector<std::string>* done, std::string* err)
{
    std::vector<std::string> bad;
    std::string why;

    std::error_code ec;
    for (fs::recursive_directory_iterator it(Fs::path(dir), fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
    {
        const std::string utf8 = Fs::utf8(it->path());
        if (!TrustedPath::isTrusted(utf8, &why))
        {
            bad.push_back(utf8);
        }
    }

    if (bad.empty())
    {
        return true;
    }

    const std::string quarantine = dir + ".quarantine-" + stamp();

    if (!TrustedPath::makePrivateDir(quarantine, 0700, &why))
    {
        *err = why;

        return false;
    }

    // moving a directory moves what is below it, so entries already gone are skipped
    for (const std::string& p : bad)
    {
        if (Fs::existsAny(p) && !moveAside(p, quarantine, done, err))
        {
            return false;
        }
    }

    return true;
}

bool StatePrep::prepareConfig(const std::string& config, const std::string& sample, std::vector<std::string>* done,
                              std::string* err)
{
    std::string why;

    if (Fs::existsAny(config) && !TrustedPath::isTrusted(config, &why) && !moveAside(config, {}, done, err))
    {
        return false;
    }

    if (!Fs::existsAny(config) && !sample.empty())
    {
        std::error_code ec;

        fs::copy_file(Fs::path(sample), Fs::path(config), fs::copy_options::none, ec);

        if (ec)
        {
            *err = "cannot create " + config + " from " + sample;

            return false;
        }

        fs::permissions(Fs::path(config), fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace,
                        ec);
        done->push_back("created " + config + " from the sample");
    }

    if (Fs::existsAny(config) && !TrustedPath::isTrusted(config, &why))
    {
        *err = why;

        return false;
    }

    return true;
}

bool StatePrep::prepare(const std::string& stateDir, const std::string& configIn, const std::string& sampleIn,
                        std::vector<std::string>* done, std::string* err)
{
    const std::string dir = normalize(stateDir);
    const std::string config = configIn.empty() ? std::string() : normalize(configIn);
    const std::string sample = sampleIn.empty() ? std::string() : normalize(sampleIn);
    std::string why;

    if (Fs::existsAny(dir) && !TrustedPath::isTrusted(dir, &why))
    {
        // ours but too open: keep it and sort out its contents below; anything else is not ours to look inside
        std::error_code ec;
        const bool oursButOpen =
            fs::is_directory(fs::symlink_status(Fs::path(dir), ec)) && TrustedPath::isOwnedByUs(dir);
        if (!oursButOpen && !moveAside(dir, {}, done, err))
        {
            return false;
        }
    }

    if (!TrustedPath::makePrivateDir(dir, 0700, &why))
    {
        *err = why;

        return false;
    }

    if (!quarantineContents(dir, done, err))
    {
        return false;
    }

    return config.empty() || prepareConfig(config, sample, done, err);
}

} // namespace updraft::agent

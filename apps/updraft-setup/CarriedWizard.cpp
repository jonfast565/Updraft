#include "CarriedWizard.h"

#include "updraft/base/Process.h"

#include <climits>
#include <cstdlib>

using namespace updraft;

CarriedWizard::CarriedWizard(const setup::SetupOptions& options)
    : m_session(options)
{}

bool CarriedWizard::hasScreen()
{
#ifdef __linux__
    const auto isSet = [](const char* name)
    {
        const char* value = std::getenv(name);

        return value && *value;
    };

    return isSet("DISPLAY") || isSet("WAYLAND_DISPLAY");
#else
    return false; // there the wizard is one program, or an app
#endif
}

std::string CarriedWizard::program() const
{
    for (const auto& entry : m_session.listing().entries)
    {
        constexpr std::string_view kProgram = "/bin/updraft-setup";
        if (!entry.isDir && entry.path.ends_with(kProgram))
        {
            return m_session.payloadFile(entry.path);
        }
    }

    return {};
}

std::optional<int> CarriedWizard::run(const std::vector<std::string>& args, std::string* why)
{
    if (!hasScreen() || !m_session.load(why))
    {
        return std::nullopt;
    }

    const std::string wizard = program();

    if (wizard.empty())
    {
        return std::nullopt;
    }

    std::vector<std::string> all{ "--sha256", m_session.packageSha256() };

    if (m_session.options().package.empty())
    {
        all.insert(all.end(), { "--package", m_session.packageCopy() });
    }

    all.insert(all.end(), args.begin(), args.end());

    base::Process::Options options;
    options.timeoutMs = INT_MAX;
    options.forwardOutput = true;
    const auto ran = base::Process::run(wizard, all, options);

    if (!ran.started)
    {
        *why = "the wizard could not be started: " + ran.error;

        return std::nullopt;
    }

    return ran.crashed ? 1 : ran.exitCode;
}

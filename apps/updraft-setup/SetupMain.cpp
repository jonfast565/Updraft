#include "SetupMain.h"

#include "Exit.h"
#ifdef UPDRAFT_SETUP_CLI_ONLY
#include "CarriedWizard.h"
#endif
#include "NoWizardNotice.h"
#include "PrintHost.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Process.h"
#include "updraft/setup/ElevatedInstall.h"
#include "updraft/setup/Elevation.h"
#include "updraft/setup/LoggingHost.h"
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include "updraft/setup_ui/Refusal.h"
#include "updraft/setup_ui/SetupWindow.h"
#include "updraft/setup_ui/Translations.h"
#endif

#include <iostream>
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QApplication>
#endif

using namespace updraft;
using namespace updraft::setup;

SetupMain::SetupMain(int argc, char** argv)
    : m_argc(argc),
      m_argv(argv),
      m_args(base::Process::arguments(argc, argv)),
      m_options(SetupOptions::parse(m_args))
{}

int SetupMain::run()
{
    if (const auto code = answered())
    {
        return *code;
    }

    start();
    m_session = std::make_unique<SetupSession>(m_options);
    showPreparing();

    if (const auto code = load())
    {
        return *code;
    }

    if (const auto code = elevated())
    {
        return *code;
    }

    if (!m_options.uninstall && m_session->packageTrust().empty())
    {
        std::cerr
            << "updraft-setup: warning: the package was not signature-checked (this installer has no root certificate built in; see --root)\n";
    }

    if (m_options.silent)
    {
        return runSilently();
    }

#ifdef UPDRAFT_SETUP_CLI_ONLY
    return Usage; // unreachable: non-silent runs were refused above
#else
    return runWizard();
#endif
}

// What ends here: a wrong command line, --help, --version, and a run without /S in the program that has no wizard
std::optional<int> SetupMain::answered() const
{
    if (!m_options.error.empty())
    {
        std::cerr << "updraft-setup: " << m_options.error << "\n" << SetupOptions::usage();
        return Usage;
    }

    if (m_options.help)
    {
        std::cout << SetupOptions::usage();
        return Ok;
    }

    if (m_options.version)
    {
        std::cout << base::BuildVersion::line("updraft-setup") << "\n";
        return Ok;
    }

#ifdef UPDRAFT_SETUP_CLI_ONLY
    if (!m_options.silent)
    {
        std::string why;
        const auto code = CarriedWizard(m_options).run(m_args, &why);

        return code ? code : why.empty() ? refuseWizard() : fail(why, Failed);
    }
#endif

    return std::nullopt;
}

#ifdef UPDRAFT_SETUP_CLI_ONLY
int SetupMain::refuseWizard()
{
    const std::string why = "This installer has no wizard. Run it from a command prompt as Administrator with /S, for "
                            "example: setup.exe /S. To deploy with Group Policy or Intune, use the .msi.";

#ifdef _WIN32
    NoWizardNotice::show(why);
#endif
    std::cerr << "updraft-setup: " << why << " (see --help)\n";
    return Usage;
}
#endif

// A silent run must not need a display; the wizard needs QApplication.
void SetupMain::start()
{
#ifndef UPDRAFT_SETUP_CLI_ONLY
    // first: it starts setup again when the graphics fail
    m_graphics = std::make_unique<quick_style::Graphics>(m_argc, m_argv);

    if (m_options.silent)
    {
        m_app = std::make_unique<QCoreApplication>(m_argc, m_argv);
    }
    else
    {
        m_app = std::make_unique<QApplication>(m_argc, m_argv);
    }

    QCoreApplication::setApplicationName(QStringLiteral("updraft-setup"));
    QGuiApplication::setQuitOnLastWindowClosed(false); // "Preparing setup" goes before the wizard comes
    setup_ui::Translations::install(QString::fromStdString(m_options.language));
#endif
}

int SetupMain::fail(const std::string& why, int code) const
{
#ifndef UPDRAFT_SETUP_CLI_ONLY
    if (!m_options.silent)
    {
        setup_ui::Refusal(QString::fromStdString(why)).exec();
        return code;
    }
#endif

    std::cerr << "updraft-setup: " << why << '\n';
    return code;
}

void SetupMain::showPreparing()
{
    if (m_options.uninstall)
    {
        return;
    }

    if (m_options.silent)
    {
        m_loading = std::make_unique<base::ConsoleProgress>();

        const auto showLoading = [this](double done, const std::string& stage)
        {
            m_loading->update(done, stage);
        };

        m_session->setLoadProgress(showLoading);
        return;
    }

#ifndef UPDRAFT_SETUP_CLI_ONLY
    m_preparing = std::make_unique<setup_ui::Preparing>();

    const auto showLoading = [this](double done, const std::string& stage)
    {
        m_preparing->update(done, QString::fromStdString(stage));
    };

    m_session->setLoadProgress(showLoading);
#endif
}

// An exit code when that failed
std::optional<int> SetupMain::load()
{
    const auto failed = m_options.uninstall              ? loadInstalled()
                        : isModifying() || isRepairing() ? loadForMaintenance()
                                                         : loadPackage();
    if (failed)
    {
        return failed;
    }

    if (m_loading)
    {
        m_loading->finish();
    }

    m_loading.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
    m_preparing.reset();
#endif
    return std::nullopt;
}

std::optional<int> SetupMain::loadInstalled()
{
    if (m_options.uninstallDir.empty())
    {
        return fail("--uninstall needs the installation directory", Usage);
    }

    std::string why;

    return m_session->loadInstalled(m_options.uninstallDir, &why) ? std::nullopt : std::optional(fail(why, Failed));
}

std::optional<int> SetupMain::loadForMaintenance()
{
    const std::string& folder = isModifying() ? m_options.modifyDir : m_options.repairDir;
    const auto kind = isModifying() ? SetupSession::Maintenance::Modify : SetupSession::Maintenance::Repair;
    std::string why;

    if (m_session->loadForMaintenance(folder, kind, &why))
    {
        return std::nullopt;
    }

    m_loading.reset();
    return fail(why, Failed);
}

std::optional<int> SetupMain::loadPackage()
{
    std::string why;

    if (m_session->load(&why))
    {
        return std::nullopt;
    }

    m_loading.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
    m_preparing.reset();
#endif
    return fail(why, Failed);
}

// Relaunch with elevation when the script asks for it (never for dry runs, sandboxes or when already elevated): the
// exit code of that run, or of the refusal
std::optional<int> SetupMain::elevated()
{
    if (!m_session->needsElevation() || m_options.dryRun || !m_options.sandbox.empty() || m_options.elevated)
    {
        return std::nullopt;
    }

    if (!m_options.silent && ElevatedInstall::isNeeded(*m_session))
    {
        return std::nullopt; // the wizard asks when it comes to that
    }

    int code = 0;

    std::string why;
    if (!Elevation::relaunch(Elevation::childArguments(m_args, m_session->packageSha256()), &code, &why))
    {
        return fail("administrator rights are required: " + why, NoElevation);
    }

    return code;
}

int SetupMain::runSilently()
{
    base::ConsoleProgress bar;

    const auto redactLine = [this](const std::string& line)
    {
        return m_session->redact(line);
    };

    PrintHost host(bar,
                   m_options.uninstall ? "Removing"
                   : isModifying()     ? "Changing"
                   : isRepairing()     ? "Repairing"
                                       : "Installing",
                   m_options.verbose, redactLine);
    const uds::RunResult result = m_options.uninstall ? m_session->uninstall(&host) : m_session->install(&host);

    if (result.ok)
    {
        bar.finish();
    }

    sayResult(result);
    return codeOf(result);
}

void SetupMain::sayResult(const uds::RunResult& result) const
{
    if (m_options.verbose)
    {
        for (const std::string& line : LoggingHost::resultLines(result, m_options.uninstall))
        {
            std::cerr << m_session->redact(line) << '\n';
        }
    }

    for (const std::string& warning : result.warnings)
    {
        std::cerr << "warning: " << m_session->redact(warning) << '\n';
    }

    if (!result.ok)
    {
        std::cerr << "updraft-setup: "
                  << (result.cancelled ? std::string("cancelled") : m_session->redact(result.error))
                  << (result.rolledBack ? " (rolled back)" : "") << '\n';
    }
}

int SetupMain::codeOf(const uds::RunResult& result) const
{
    if (result.ok)
    {
        return Ok;
    }

    return result.cancelled                  ? Cancelled
           : m_session->activationFailed()   ? ActivationFailed
           : m_session->requirementsFailed() ? RequirementsNotMet
                                             : Failed;
}

#ifndef UPDRAFT_SETUP_CLI_ONLY
int SetupMain::runWizard()
{
    using setup_ui::Mode;
    setup_ui::SetupWindow window(*m_session, m_options.uninstall ? Mode::Uninstall
                                             : isModifying()     ? Mode::Modify
                                             : isRepairing()     ? Mode::Repair
                                                                 : Mode::Install);

    window.show();
    QGuiApplication::setQuitOnLastWindowClosed(true);
    m_app->exec();

    if (!window.wizard()->finished())
    {
        return Cancelled;
    }

    return window.wizard()->result().ok ? Ok : Failed;
}
#endif

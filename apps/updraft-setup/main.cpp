// updraft-setup: installer / uninstaller front-end. Silent (/S) runs need no display; otherwise the wizard is shown.
// With a package appended to this executable (updraftctl sfx) it is a single-file installer.
#include "Exit.h"
#include "NoWizardNotice.h"
#include "PrintHost.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/ConsoleProgress.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/setup/Elevation.h"
#include "updraft/setup/LoggingHost.h"
#include "updraft/setup/SetupSession.h"
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include "updraft/quick_style/Graphics.h"
#include "updraft/setup_ui/Preparing.h"
#include "updraft/setup_ui/Refusal.h"
#include "updraft/setup_ui/SetupWindow.h"
#include "updraft/setup_ui/Translations.h"
#endif

#include <iostream>
#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#endif
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QApplication>
#endif

#ifndef UPDRAFT_SETUP_CLI_ONLY
// UPDRAFT_SETUP_CLI_ONLY builds the self-contained stub (no Qt, no wizard): silent installs only.
#endif
using namespace updraft;
using namespace updraft::setup;

int main(int argc, char** argv)
{
    const std::vector<std::string> args = base::Process::arguments(argc, argv);
    SetupOptions opt = SetupOptions::parse(args);
    std::ostream& err = std::cerr;

    if (!opt.error.empty())
    {
        err << "updraft-setup: " << opt.error << "\n" << SetupOptions::usage();
        return Usage;
    }

    if (opt.help)
    {
        std::cout << SetupOptions::usage();
        return Ok;
    }

    if (opt.version)
    {
        std::cout << base::BuildVersion::line("updraft-setup") << "\n";
        return Ok;
    }

#ifdef UPDRAFT_SETUP_CLI_ONLY
    if (!opt.silent)
    {
        const std::string msg =
            "This installer has no wizard. Run it from a command prompt as Administrator with /S, for "
            "example: UpdraftSetup.exe /S. To deploy with Group Policy or Intune, use the .msi.";
#ifdef _WIN32
        NoWizardNotice::show(msg);
#endif
        err << "updraft-setup: " << msg << " (see --help)\n";
        return Usage;
    }
#else
    const quick_style::Graphics graphics(argc, argv); // first: it starts setup again when the graphics fail
    // A silent run must not need a display; the wizard needs QApplication.
    std::unique_ptr<QCoreApplication> app;

    if (opt.silent)
    {
        app = std::make_unique<QCoreApplication>(argc, argv);
    }
    else
    {
        app = std::make_unique<QApplication>(argc, argv);
    }

    QCoreApplication::setApplicationName(QStringLiteral("updraft-setup"));
    QGuiApplication::setQuitOnLastWindowClosed(false); // "Preparing setup" goes before the wizard comes
    setup_ui::Translations::install(QString::fromStdString(opt.language));
#endif

    auto fail = [&](const std::string& msg, int code)
    {
        if (opt.silent)
        {
            err << "updraft-setup: " << msg << '\n';
        }
#ifndef UPDRAFT_SETUP_CLI_ONLY
        else
        {
            setup_ui::Refusal(QString::fromStdString(msg)).exec();
        }
#else
        else
        {
            err << "updraft-setup: " << msg << '\n';
        }
#endif
        return code;
    };

    SetupSession session(opt);
    std::string text;
    // Preparing a large package (copy, hash, unpack) takes a while before anything else can be shown.
    std::unique_ptr<base::ConsoleProgress> prepBar;

    if (opt.silent && !opt.uninstall)
    {
        prepBar = std::make_unique<base::ConsoleProgress>();
        const auto loadProgress = [&](double f, const std::string& stage)
        {
            prepBar->update(f, stage);
        };

        session.setLoadProgress(loadProgress);
    }

#ifndef UPDRAFT_SETUP_CLI_ONLY
    std::unique_ptr<setup_ui::Preparing> preparing;

    if (!opt.silent && !opt.uninstall)
    {
        preparing = std::make_unique<setup_ui::Preparing>();
        const auto loadProgress = [&](double f, const std::string& stage)
        {
            preparing->update(f, QString::fromStdString(stage));
        };

        session.setLoadProgress(loadProgress);
    }
#endif

    const bool modify = !opt.modifyDir.empty();
    const bool repair = !opt.repairDir.empty();

    if (opt.uninstall)
    {
        if (opt.uninstallDir.empty())
        {
            return fail("--uninstall needs the installation directory", Usage);
        }

        if (!session.loadInstalled(opt.uninstallDir, &text))
        {
            return fail(text, Failed);
        }
    }
    else if (modify || repair)
    {
        if (!session.loadForMaintenance(modify ? opt.modifyDir : opt.repairDir,
                                        modify ? SetupSession::Maintenance::Modify : SetupSession::Maintenance::Repair,
                                        &text))
        {
            prepBar.reset();
            return fail(text, Failed);
        }
    }
    else if (!session.load(&text))
    {
        prepBar.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
        preparing.reset();
#endif
        return fail(text, Failed);
    }

    if (prepBar)
    {
        prepBar->finish();
    }

    prepBar.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
    preparing.reset();
#endif

    // Relaunch with elevation when the script asks for it (never for dry runs, sandboxes or when already elevated).
    if (session.needsElevation() && !opt.dryRun && opt.sandbox.empty() && !opt.elevated)
    {
        int code = 0;

        std::string why;
        if (!Elevation::relaunch(Elevation::childArguments(args, session.packageSha256()), &code, &why))
        {
            return fail("administrator rights are required: " + why, NoElevation);
        }

        return code;
    }

    if (!opt.uninstall && session.packageTrust().empty())
    {
        err << "updraft-setup: warning: the package was not signature-checked (this installer has no root certificate built in; see --root)\n";
    }

    if (opt.silent)
    {
        base::ConsoleProgress bar;
        const auto redactLine = [&session](const std::string& l)
        {
            return session.redact(l);
        };

        PrintHost host(bar,
                       opt.uninstall ? "Removing"
                       : modify      ? "Changing"
                       : repair      ? "Repairing"
                                     : "Installing",
                       opt.verbose, redactLine);
        const uds::RunResult result = opt.uninstall ? session.uninstall(&host) : session.install(&host);

        if (result.ok)
        {
            bar.finish();
        }

        if (opt.verbose)
        {
            for (const std::string& l : LoggingHost::resultLines(result, opt.uninstall))
            {
                err << session.redact(l) << '\n';
            }
        }

        for (const std::string& w : result.warnings)
        {
            err << "warning: " << session.redact(w) << '\n';
        }

        if (!result.ok)
        {
            err << "updraft-setup: " << (result.cancelled ? std::string("cancelled") : session.redact(result.error))
                << (result.rolledBack ? " (rolled back)" : "") << '\n';
            return result.cancelled               ? Cancelled
                   : session.activationFailed()   ? ActivationFailed
                   : session.requirementsFailed() ? RequirementsNotMet
                                                  : Failed;
        }

        return Ok;
    }

#ifdef UPDRAFT_SETUP_CLI_ONLY
    return Usage; // unreachable: non-silent runs were refused above
#else
    using setup_ui::Mode;
    setup_ui::SetupWindow window(session, opt.uninstall ? Mode::Uninstall
                                          : modify      ? Mode::Modify
                                          : repair      ? Mode::Repair
                                                        : Mode::Install);
    window.show();
    QGuiApplication::setQuitOnLastWindowClosed(true);
    app->exec();

    if (!window.wizard()->finished())
    {
        return Cancelled;
    }

    return window.wizard()->result().ok ? Ok : Failed;
#endif
}

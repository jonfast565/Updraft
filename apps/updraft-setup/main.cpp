// updraft-setup: installer / uninstaller front-end. Silent (/S) runs need no display; otherwise the wizard is shown.
// With a package appended to this executable (updraftctl sfx) it is a single-file installer.
#include "updraft/setup/Elevation.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Process.h"
#include "updraft/base/Progress.h"
#include "updraft/base/Text.h"
#include <functional>
#include <iostream>
#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#endif
// UPDRAFT_SETUP_CLI_ONLY builds the self-contained stub (no Qt, no wizard): silent installs only.
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include "updraft/quick_style/Graphics.h"
#include "updraft/setup_ui/SetupNotices.h"
#include "updraft/setup_ui/SetupWindow.h"
#include "updraft/setup_ui/Translations.h"
#include <QApplication>
#endif

using namespace updraft;
using namespace updraft::setup;

namespace
{

enum Exit
{
    Ok = 0,
    Failed = 1,
    Cancelled = 2,
    Usage = 3,
    NoElevation = 4,
    ActivationFailed = 5,
    RequirementsNotMet = 6
};

// Silent runs: details on stdout as before, plus a progress bar on stderr when it is a terminal.
struct PrintHost : uds::Host
{
    base::ConsoleProgress& bar;
    uds::OpProgress p;
    std::string verb;
    bool verbose = false;                                  // --verbose: every step too, as in the --log file
    std::function<std::string(const std::string&)> redact; // masks the license key

    PrintHost(base::ConsoleProgress& b, std::string v, bool verb_, std::function<std::string(const std::string&)> r)
        : bar(b),
          verb(std::move(v)),
          verbose(verb_),
          redact(std::move(r))
    {}

    void detail(const std::string& l) override { bar.note(redact(l)); }

    void progress(int i, int n, const std::string& d) override
    {
        if (verbose)
        {
            if (const std::string l = LoggingHost::stepLine(i, n, d); !l.empty())
            {
                bar.note(redact(l));
            }
        }

        p.op(i, n, d);
        show();
    }

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        p.step(done, total, item);
        show();
    }

    void show()
    {
        const std::string item = p.item();
        bar.update(p.fraction(), verb + ": step " + std::to_string(p.index() + 1) + " of " + std::to_string(p.count()) +
                                     (item.empty() ? std::string() : " · " + item));
    }
};
#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
// Double-clicked, the stub's console closes as it exits: say it in a message box instead. Only when Explorer started it:
// a shell shows stderr, and a service, task or test harness may have nobody to close a box.
struct NoWizardNotice
{
    static void show(const std::string& msg)
    {
        if (!startedByExplorer())
        {
            return;
        }

        const std::u16string text = base::Text::toUtf16(msg);
        MessageBoxW(nullptr, reinterpret_cast<const wchar_t*>(text.c_str()), L"Updraft Setup",
                    MB_OK | MB_ICONINFORMATION);
    }

    static bool startedByExplorer()
    {
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

        if (snap == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        const DWORD parent = entry(snap, GetCurrentProcessId()).th32ParentProcessID;
        const bool explorer = parent != 0 && _wcsicmp(entry(snap, parent).szExeFile, L"explorer.exe") == 0;
        CloseHandle(snap);
        return explorer;
    }

    static PROCESSENTRY32W entry(HANDLE snap, DWORD pid)
    {
        PROCESSENTRY32W e{};
        e.dwSize = sizeof e;

        for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        {
            if (e.th32ProcessID == pid)
            {
                return e;
            }
        }

        return PROCESSENTRY32W{ sizeof(PROCESSENTRY32W) };
    }
};
#endif

}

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
    std::string e;
    // Preparing a large package (copy, hash, unpack) takes a while before anything else can be shown.
    std::unique_ptr<base::ConsoleProgress> prepBar;

    if (opt.silent && !opt.uninstall)
    {
        prepBar = std::make_unique<base::ConsoleProgress>();
        session.setLoadProgress(
            [&](double f, const std::string& stage)
            {
                prepBar->update(f, stage);
            });
    }

#ifndef UPDRAFT_SETUP_CLI_ONLY
    std::unique_ptr<setup_ui::Preparing> preparing;

    if (!opt.silent && !opt.uninstall)
    {
        preparing = std::make_unique<setup_ui::Preparing>();
        session.setLoadProgress(
            [&](double f, const std::string& stage)
            {
                preparing->update(f, QString::fromStdString(stage));
            });
    }
#endif

    const bool modify = !opt.modifyDir.empty(), repair = !opt.repairDir.empty();

    if (opt.uninstall)
    {
        if (opt.uninstallDir.empty())
        {
            return fail("--uninstall needs the installation directory", Usage);
        }

        if (!session.loadInstalled(opt.uninstallDir, &e))
        {
            return fail(e, Failed);
        }
    }
    else if (modify || repair)
    {
        if (!session.loadForMaintenance(modify ? opt.modifyDir : opt.repairDir,
                                        modify ? SetupSession::Maintenance::Modify : SetupSession::Maintenance::Repair,
                                        &e))
        {
            prepBar.reset();
            return fail(e, Failed);
        }
    }
    else if (!session.load(&e))
    {
        prepBar.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
        preparing.reset();
#endif
        return fail(e, Failed);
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
        PrintHost host(bar,
                       opt.uninstall ? "Removing"
                       : modify      ? "Changing"
                       : repair      ? "Repairing"
                                     : "Installing",
                       opt.verbose,
                       [&session](const std::string& l)
                       {
                           return session.redact(l);
                       });
        const uds::RunResult r = opt.uninstall ? session.uninstall(&host) : session.install(&host);

        if (r.ok)
        {
            bar.finish();
        }

        if (opt.verbose)
        {
            for (const std::string& l : LoggingHost::resultLines(r, opt.uninstall))
            {
                err << session.redact(l) << '\n';
            }
        }

        for (const std::string& w : r.warnings)
        {
            err << "warning: " << session.redact(w) << '\n';
        }

        if (!r.ok)
        {
            err << "updraft-setup: " << (r.cancelled ? std::string("cancelled") : session.redact(r.error))
                << (r.rolledBack ? " (rolled back)" : "") << '\n';
            return r.cancelled                    ? Cancelled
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

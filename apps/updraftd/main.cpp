// updraftd — the Updraft update agent (headless; no GUI dependencies).
//   updraftd --config FILE [--foreground | --daemonize [--pidfile F]]
//   updraftd install-service|uninstall-service --config FILE [--user|--system]
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/core/Paths.h"
#include "updraft/core/TrustedPath.h"
#include "updraft/io/Metered.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/io/QtReactor.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>
#include <QTextStream>
#include <csignal>
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN)
#include "ServiceWin.h"
#endif
#ifndef Q_OS_WIN
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

namespace {
QTextStream &err() { static QTextStream s(stderr); return s; }

#ifndef Q_OS_WIN
int g_sigPipe[2];
void onSignal(int) { const char c = 1; (void)!::write(g_sigPipe[1], &c, 1); }

bool daemonize(const QString &pidfile)
{
    if (fork() > 0) _exit(0);
    if (setsid() < 0) return false;
    if (fork() > 0) _exit(0);
    umask(022);   // see runService
    if (chdir("/") != 0) return false;
    // stdio to /dev/null: the daemon logs to the state database
    freopen("/dev/null", "r", stdin);
    freopen("/dev/null", "w", stdout);
    freopen("/dev/null", "w", stderr);
    if (!pidfile.isEmpty()) {
        QFile f(pidfile);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QByteArray::number(qint64(getpid())) + "\n");
    }
    return true;
}
#endif

int runService(const QString &configPath)
{
#ifndef Q_OS_WIN
    // Explicit, whoever started us: installed software must be readable by its users (scripts create directories with
    // the process umask), while the agent's own state is protected by its 0700 state directory, not by the umask.
    umask(022);
#endif
    // The config names commands this process runs (health checks, the self-update restart) and the publisher key it
    // trusts: refuse one that another user could have written.
    if (QString why; !updraft::isTrustedPath(configPath, &why)) { err() << "error: unsafe config file: " << why << "\n"; return 1; }
    QFile f(configPath);
    if (!f.open(QIODevice::ReadOnly)) { err() << "error: cannot read " << configPath << "\n"; return 1; }
    std::string perr;
    auto cfg = AgentConfig::fromJson(f.readAll().toStdString(), &perr);
    if (!cfg) { err() << "error: " << configPath << ": " << QString::fromStdString(perr) << "\n"; return 1; }
    std::string why;
    updraft::io::QtReactor reactor;
    updraft::io::QtNetwork network;
    if (const auto px = AgentService::proxyFor(*cfg)) network.setProxy(*px);
    AgentService svc(*cfg, {reactor, network.http(), &updraft::io::Metered::now});
    if (!svc.start(&why)) { err() << "error: " << QString::fromStdString(why) << "\n"; return 1; }
    err() << "updraftd: listening on " << QString::fromStdString(cfg->ipcName) << ", " << cfg->products.size() << " product(s)\n";
    // Self-update: leave with a failure code so launchd (KeepAlive) / systemd (Restart=on-failure) / the SCM start the new binary.
    svc.engine().addEventListener([](const std::string &name, const updraft::base::Json &) {
        if (name == "restartPending") QTimer::singleShot(1000, [] { QCoreApplication::exit(75); });
    });
    return QCoreApplication::exec();
}

int installService(const QString &configPath, Scope scope, bool remove)
{
    const QString home = QDir::homePath();
    const QString path = QString::fromStdString(ServiceUnit::serviceFilePath(scope, home.toStdString()));
    if (remove) {
        if (QFile::exists(path) && !QFile::remove(path)) { err() << "error: cannot remove " << path << "\n"; return 1; }
        err() << "removed " << path << "\n";
        return 0;
    }
    ServiceSpec s;
    s.exePath = QCoreApplication::applicationFilePath().toStdString();
    s.configPath = QFileInfo(configPath).absoluteFilePath().toStdString();
    s.scope = scope;
#ifdef Q_OS_MACOS
    s.logPath = scope == Scope::System ? std::string("/var/log/updraftd.log") : home.toStdString() + "/Library/Logs/updraftd.log";
    const QString text = QString::fromStdString(ServiceUnit::launchdPlist(s));
#else
    const QString text = QString::fromStdString(ServiceUnit::systemdUnit(s));
#endif
    if (text.isEmpty()) { err() << "error: the service file cannot hold these paths (control characters or invalid UTF-8)\n"; return 1; }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { err() << "error: cannot write " << path << " (" << f.errorString() << ")" << (scope == Scope::System ? " — system services need root\n" : "\n"); return 1; }
    f.write(text.toUtf8());
    err() << "wrote " << path << "\n";
#ifdef Q_OS_MACOS
    err() << "enable with: launchctl bootstrap " << (scope == Scope::System ? "system" : "gui/$(id -u)") << " " << path << "\n";
#else
    err() << "enable with: systemctl " << (scope == Scope::User ? "--user " : "") << "enable --now updraftd.service\n";
#endif
    return 0;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("updraftd");
    QCommandLineParser p;
    p.setApplicationDescription("Updraft update agent");
    p.addHelpOption();
    p.addPositionalArgument("command", "install-service | uninstall-service | prepare-state (omit to run the agent)", "[command]");
    p.addOptions({{"config", "Agent configuration (JSON)", "file"},
                  {"foreground", "Run in the foreground (default; for launchd/systemd/dev)"},
                  {"daemonize", "Detach from the terminal (POSIX; for systems without a service manager)"},
                  {"pidfile", "Write the daemon's pid here (with --daemonize)", "file"},
                  {"user", "Per-user scope"},
                  {"system", "Machine-wide scope (default)"},
                  {"service", "Run under the Windows Service Control Manager"},
                  {"state-dir", "prepare-state: the directory holding the agent's config and state", "dir"},
                  {"sample", "prepare-state: config to start from when there is none", "file"}});
    p.process(app);
    if (!p.isSet("config")) { err() << "error: --config is required\n"; return 3; }
    const Scope scope = p.isSet("user") ? Scope::User : Scope::System;
    const QStringList pos = p.positionalArguments();
    if (!pos.isEmpty()) {
        if (pos[0] == "install-service") return installService(p.value("config"), scope, false);
        if (pos[0] == "uninstall-service") return installService(p.value("config"), scope, true);
        if (pos[0] == "prepare-state") {
            // installers run this (elevated) before the first start; see updraft/agent/StatePrep.h
            if (!p.isSet("state-dir")) { err() << "error: prepare-state needs --state-dir\n"; return 3; }
            std::vector<std::string> done;
            std::string why;
            const bool ok = StatePrep::prepare(p.value("state-dir").toStdString(), p.value("config").toStdString(), p.value("sample").toStdString(), &done, &why);
            for (const std::string &d : done) err() << "updraftd: " << QString::fromStdString(d) << "\n";
            if (!ok) { err() << "error: " << QString::fromStdString(why) << "\n"; return 1; }
            return 0;
        }
        err() << "error: unknown command '" << pos[0] << "'\n";
        return 3;
    }
#ifndef Q_OS_WIN
    if (p.isSet("daemonize") && !daemonize(p.value("pidfile"))) { err() << "error: cannot daemonize\n"; return 1; }
    if (::pipe(g_sigPipe) == 0) {   // async-signal-safe shutdown: the handler only writes a byte
        auto *n = new QSocketNotifier(g_sigPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(n, &QSocketNotifier::activated, &app, [] { QCoreApplication::quit(); });
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
    }
#endif
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN)
    if (p.isSet("service")) {
        QString why;
        if (!beginWindowsService(&why)) { err() << "error: " << why << "\n"; return 1; }
        const int code = runService(p.value("config"));
        endWindowsService(code);
        return code;
    }
#else
    if (p.isSet("service")) { err() << "error: --service needs a Windows build with UPDRAFT_WINDOWS_SUPPORT=ON\n"; return 3; }
#endif
    return runService(p.value("config"));
}

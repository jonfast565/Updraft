#include "updraft/setup/Elevation.h"

#include <QCoreApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#include <shellapi.h>
#endif

namespace updraft::setup {

bool isElevated()
{
#ifdef Q_OS_UNIX
    return geteuid() == 0;
#elif defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN)
    return IsUserAnAdmin() != FALSE;
#else
    return false;
#endif
}

namespace {
QString shellQuote(const QString &s) { return u'\'' + QString(s).replace(u'\'', QStringLiteral("'\\''")) + u'\''; }
}

QStringList elevatedArguments(const QStringList &args, const QString &packageSha256)
{
    QStringList full{QStringLiteral("--elevated")};
    if (!packageSha256.isEmpty()) {
        // the child re-checks its own copy against what the parent saw; an explicit --sha256 is kept as given
        bool given = false;
        for (const QString &a : args) given |= a == u"--sha256";
        if (!given) full << QStringLiteral("--sha256") << packageSha256;
    }
    for (const QString &a : args)
        if (a != u"--elevated") full << a;
    return full;
}

QString windowsCommandLine(const QStringList &args)
{
    QStringList out;
    for (const QString &a : args) {
        if (!a.isEmpty() && !a.contains(QRegularExpression(QStringLiteral("[ \t\n\v\"]")))) { out << a; continue; }
        QString q = QStringLiteral("\"");
        int backslashes = 0;
        for (const QChar c : a) {
            if (c == u'\\') { ++backslashes; continue; }
            if (c == u'"') q += QString(backslashes * 2 + 1, u'\\');
            else q += QString(backslashes, u'\\');
            backslashes = 0;
            q += c;
        }
        q += QString(backslashes * 2, u'\\');   // before the closing quote, backslashes must be doubled
        q += u'"';
        out << q;
    }
    return out.join(u' ');
}

bool relaunchElevated(const QStringList &args, int *exitCode, QString *err)
{
    const QString self = QCoreApplication::applicationFilePath();
    const QStringList &full = args;   // already elevatedArguments()
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN)
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    const std::wstring file = self.toStdWString(), params = windowsCommandLine(full).toStdWString();
    sei.lpFile = file.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_NORMAL;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) { if (err) *err = QStringLiteral("elevation was declined or failed"); return false; }
    WaitForSingleObject(sei.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    *exitCode = int(code);
    return true;
#elif defined(Q_OS_MACOS)
    QStringList quoted;
    for (const QString &a : full) quoted << shellQuote(a);
    const QString script = QStringLiteral("do shell script %1 with administrator privileges")
                               .arg(QStringLiteral("\"") + (shellQuote(self) + u' ' + quoted.join(u' ')).replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\"")) + u'"');
    QProcess p;
    p.start(QStringLiteral("osascript"), {QStringLiteral("-e"), script});
    p.waitForFinished(-1);
    if (p.exitStatus() != QProcess::NormalExit || (p.exitCode() != 0 && p.readAllStandardError().contains("User canceled"))) {
        if (err) *err = QStringLiteral("elevation was declined");
        return false;
    }
    *exitCode = p.exitCode();
    return true;
#elif defined(Q_OS_UNIX)
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (pkexec.isEmpty()) { if (err) *err = QStringLiteral("pkexec is not installed; re-run with sudo"); return false; }
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.start(pkexec, QStringList{self} + full);
    p.waitForFinished(-1);
    if (p.exitCode() == 126 || p.exitCode() == 127) { if (err) *err = QStringLiteral("elevation was declined"); return false; }
    *exitCode = p.exitCode();
    return true;
#else
    Q_UNUSED(full); Q_UNUSED(exitCode);
    if (err) *err = QStringLiteral("elevation is not available in this build (configure with -DUPDRAFT_WINDOWS_SUPPORT=ON)");
    return false;
#endif
}

} // namespace updraft::setup

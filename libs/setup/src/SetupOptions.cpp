#include "updraft/setup/SetupOptions.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace updraft::setup {

uds::SystemContext SetupOptions::system() const
{
    if (systemOverride) return *systemOverride;
    return sandbox.isEmpty() ? uds::SystemContext::host() : uds::SystemContext::sandbox(sandbox.toStdString());
}

QString setupUsage()
{
    return QStringLiteral(
        "usage: updraft-setup [options]\n"
        "  /S, --silent            no UI; message boxes take their /SD defaults\n"
        "  /D=DIR, --dir DIR       install directory (as the last argument, /D= may contain spaces)\n"
        "  --package FILE          install this .upkg (default: the package embedded in this executable)\n"
        "  --sha256 HEX            refuse the package unless it has this SHA-256\n"
        "  --public-key KEY|FILE   publisher key (base64) to check the package signature with (installers with a\n"
        "                          built-in key ignore no signature and accept no other key)\n"
        "  --signature FILE        package signature (default: PACKAGE.sig, or the one embedded in this installer)\n"
        "  --lang xx | /LANG=xx    language for LangString texts and the wizard (default: system locale)\n"
        "  /PAGE.id.VAR=value      answer field VAR of custom page `id` (checked against the script)\n"
        "  --set NAME=VALUE        answer a custom page field (repeatable; unanswered fields use their defaults)\n"
        "  --sections a,b          install only these sections (required ones are always installed)\n"
        "  --dry-run               describe what would happen without changing anything\n"
        "  --log FILE              append the install log to FILE\n"
        "  --verbose               with /S: print every step on stderr\n"
        "  --uninstall [DIR]       remove an installation made by this tool\n"
        "  --modify DIR            change which components of an installation are installed (with /S: --sections)\n"
        "  --repair DIR            install again over an installation with the choices it was made with\n"
        "  --help\n");
}

QString builtInPublicKey()
{
#ifdef UPDRAFT_SETUP_PUBLIC_KEY
    return QStringLiteral(UPDRAFT_SETUP_PUBLIC_KEY);
#else
    return {};
#endif
}

bool resolveTrustAnchor(const QString &builtIn, const QString &given, QByteArray *key, QString *err)
{
    QByteArray g = given.trimmed().toUtf8();
    if (!g.isEmpty() && QFileInfo(given).isFile()) {
        QFile f(given);
        if (!f.open(QIODevice::ReadOnly)) { *err = QStringLiteral("cannot read the key file %1").arg(given); return false; }
        g = f.read(4096).trimmed();
    }
    const QByteArray b = builtIn.trimmed().toUtf8();
    if (!b.isEmpty()) {
        if (!g.isEmpty() && g != b) { *err = QStringLiteral("this installer only trusts its built-in publisher key; --public-key may not replace it"); return false; }
        *key = b;
        return true;
    }
    *key = g;
    return true;
}

SetupOptions parseSetupArgs(const QStringList &args)
{
    SetupOptions o;
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        auto value = [&](const QString &name) -> QString {
            if (i + 1 >= args.size()) { o.error = QStringLiteral("%1 needs a value").arg(name); return {}; }
            return args[++i];
        };
        if (a.compare(QStringLiteral("/S"), Qt::CaseInsensitive) == 0 || a == u"--silent") o.silent = true;
        else if (a.startsWith(QStringLiteral("/D="), Qt::CaseInsensitive)) {
            // NSIS: everything after /D= (to the end of the command line) is the directory, spaces included.
            QStringList rest{a.mid(3)};
            while (i + 1 < args.size()) rest << args[++i];
            o.instDir = rest.join(u' ');
        }
        else if (a == u"--dir") o.instDir = value(a);
        else if (a == u"--lang") o.language = value(a);
        else if (a.startsWith(QStringLiteral("/LANG="), Qt::CaseInsensitive)) o.language = a.mid(6);
        else if (a == u"--set") {
            const QString kv = value(a);
            const int eq = kv.indexOf(u'=');
            if (eq <= 0) { o.error = QStringLiteral("--set expects NAME=VALUE"); break; }
            o.vars.insert(kv.left(eq).toUpper(), kv.mid(eq + 1));
        }
        else if (a.startsWith(QStringLiteral("/PAGE."), Qt::CaseInsensitive)) {
            // key=value split at the first '=' (ids and names never contain one); the page id may contain dots, so the
            // variable is what follows the last dot of the key
            const int eq = a.indexOf(u'=');
            const QString key = eq < 0 ? QString() : a.mid(6, eq - 6);
            const int dot = key.lastIndexOf(u'.');
            static const QRegularExpression varRe(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
            if (eq < 0 || dot <= 0 || !varRe.match(key.mid(dot + 1)).hasMatch()) { o.error = QStringLiteral("expected /PAGE.<page id>.<VAR>=value, got '%1'").arg(a); break; }
            o.pageAnswers << PageAnswer{key.left(dot), key.mid(dot + 1).toUpper(), a.mid(eq + 1)};
        }
        else if (a == u"--package") o.package = value(a);
        else if (a == u"--public-key") o.publicKey = value(a);
        else if (a == u"--signature") o.signatureFile = value(a);
        else if (a == u"--sha256") {
            o.expectedSha256 = value(a).toLower();
            static const QRegularExpression hex(QRegularExpression::anchoredPattern(QStringLiteral("[0-9a-f]{64}")));
            if (o.error.isEmpty() && !hex.match(o.expectedSha256).hasMatch()) o.error = QStringLiteral("--sha256 expects 64 hex digits");
        }
        else if (a == u"--sections") { o.sections = value(a).split(u',', Qt::SkipEmptyParts); o.sectionsGiven = true; }
        else if (a == u"--dry-run") o.dryRun = true;
        else if (a == u"--verbose") o.verbose = true;
        else if (a == u"--log") o.logFile = value(a);
        else if (a == u"--sandbox") o.sandbox = value(a);
        else if (a == u"--allow-foreign-target") o.allowForeignTarget = true;
        else if (a == u"--elevated") o.elevated = true;
        else if (a == u"--uninstall") {
            o.uninstall = true;
            const QString next = i + 1 < args.size() ? args[i + 1] : QString();
            const bool isFlag = next.startsWith(u'-') || next.compare(QStringLiteral("/S"), Qt::CaseInsensitive) == 0 || next.startsWith(QStringLiteral("/D="), Qt::CaseInsensitive);
            if (!next.isEmpty() && !isFlag) o.uninstallDir = args[++i];
        }
        else if (a == u"--modify") o.modifyDir = value(a);
        else if (a == u"--repair") o.repairDir = value(a);
        else if (a == u"--help" || a == u"-h" || a == u"/?") o.help = true;
        else o.error = QStringLiteral("unknown argument '%1'").arg(a);
        if (!o.error.isEmpty()) break;
    }
    if (o.error.isEmpty() && int(o.uninstall) + int(!o.modifyDir.isEmpty()) + int(!o.repairDir.isEmpty()) > 1)
        o.error = QStringLiteral("--uninstall, --modify and --repair cannot be combined");
    return o;
}

} // namespace updraft::setup

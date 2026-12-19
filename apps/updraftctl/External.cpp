#include "External.h"
#include "HttpSync.h"
#include "updraft/core/QtJson.h"

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextStream>

using namespace updraft;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 3;
constexpr qint64 kMaxDownload = 8LL << 30;
QTextStream &out() { static QTextStream s(stdout); return s; }
QTextStream &err() { static QTextStream s(stderr); return s; }

// Works out what kind of installer a file is from its extension and a look inside; the publisher can always say --type.
class InstallerSniffer {
public:
    static std::optional<InstallerSpec::Type> typeOf(const QString &path, QString *why)
    {
        const QString ext = QFileInfo(path).suffix().toLower();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) { *why = QStringLiteral("cannot read %1").arg(path); return std::nullopt; }
        const QByteArray head = f.read(8 << 20);
        if (ext == u"msi" && head.startsWith(QByteArray::fromHex("D0CF11E0A1B11AE1"))) return InstallerSpec::Type::Msi;
        if (ext == u"pkg" && head.startsWith("xar!")) return InstallerSpec::Type::Pkg;
        if (ext == u"dmg") { *why = QStringLiteral("disk images are not supported yet; publish the .pkg inside it"); return std::nullopt; }
        if (ext == u"exe") {
            if (head.contains("Inno Setup Setup Data")) return InstallerSpec::Type::Inno;
            if (head.contains("NullsoftInst")) return InstallerSpec::Type::Nsis;
        }
        *why = QStringLiteral("cannot tell what kind of installer %1 is; say --type (msi, nsis, inno, pkg, qtifw or custom)").arg(QFileInfo(path).fileName());
        return std::nullopt;
    }
};

struct Measured { QString sha256; qint64 size = 0; };

// One pass over a download: size and hash, nothing kept on disk.
std::optional<Measured> measureUrl(const QUrl &url, QString *why)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 size = 0, total = -1;
    bool tooBig = false;
    io::HttpRequest req;
    req.url = url.toEncoded().toStdString();
    HttpSync::Options o;
    o.followRedirects = true;   // vendor links usually redirect to a CDN; never to plain http
    o.onHead = [&](const io::HttpResponse &r) {
        bool ok = false;
        const qint64 n = QByteArray::fromStdString(r.header("Content-Length")).trimmed().toLongLong(&ok);
        total = ok ? n : -1;
    };
    o.onChunk = [&](std::string_view b) {
        size += qint64(b.size());
        hash.addData(QByteArrayView(b.data(), qsizetype(b.size())));
        err() << "\r  " << (size >> 20) << " MiB" << (total > 0 ? QStringLiteral(" of %1 MiB").arg(total >> 20) : QString()) << "   " << Qt::flush;
        tooBig = size > kMaxDownload;
        return !tooBig;
    };
    const HttpSync::Reply r = HttpSync::run(std::move(req), o);
    err() << "\n";
    if (tooBig) { *why = QStringLiteral("the download is larger than 8 GiB"); return std::nullopt; }
    if (!r.error.empty()) { *why = QString::fromStdString(r.error); return std::nullopt; }
    if (r.status != 200) { *why = QStringLiteral("HTTP %1").arg(r.status); return std::nullopt; }
    return Measured{QString::fromLatin1(hash.result().toHex()), size};
}

std::optional<QList<int>> codes(const QStringList &values, QString *why)
{
    QList<int> out;
    for (const QString &v : values) {
        bool ok = false;
        const int c = v.toInt(&ok);
        if (!ok || c < 0 || c > 65535) { *why = QStringLiteral("'%1' is not an exit code").arg(v); return std::nullopt; }
        out << c;
    }
    return out;
}
} // namespace

std::optional<std::vector<publish::ExternalInput>> loadExternals(const QStringList &specFiles, QString *why)
{
    std::vector<publish::ExternalInput> result;
    for (const QString &path : specFiles) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) { *why = QStringLiteral("cannot read %1").arg(path); return std::nullopt; }
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (!doc.isObject()) { *why = QStringLiteral("%1: not a JSON object: %2").arg(path, pe.errorString()); return std::nullopt; }
        const QJsonObject o = doc.object();
        QString spec_why;
        std::string parse_why;
        const auto installer = InstallerSpec::fromJson(QtJson::fromQt(o.value(u"installer")), &parse_why);
        if (!installer) { *why = QStringLiteral("%1: %2").arg(path, QString::fromStdString(parse_why)); return std::nullopt; }
        publish::ExternalInput e;
        e.platform = o.value(u"platform").toString().toStdString();
        e.installer = *installer;
        const QString url = o.value(u"url").toString();
        e.url = url.toStdString();
        e.sha256 = o.value(u"sha256").toString().toStdString();
        e.size = o.value(u"size").toInteger();
        const QString file = o.value(u"file").toString();
        if (!file.isEmpty()) e.file = (QFileInfo(file).isRelative() ? QFileInfo(path).dir().filePath(file) : file).toStdString();
        if (!url.isEmpty() && (e.sha256.empty() || e.size <= 0)) {
            err() << "measuring " << url << " (once, at publish time)…\n";
            const auto m = measureUrl(QUrl(url), &spec_why);
            if (!m) { *why = QStringLiteral("%1: %2").arg(url, spec_why); return std::nullopt; }
            e.sha256 = m->sha256.toStdString();
            e.size = m->size;
        }
        result.push_back(std::move(e));
    }
    return result;
}

int cmdExternal(const QStringList &args)
{
    QCommandLineParser p;
    p.addOptions({{"url", "Pinned vendor download (https); the file is measured once, not stored", "url"},
                  {"sha256", "With --url: the SHA-256 you already know (otherwise it is measured)", "hex"}, {"size", "With --url: the size in bytes", "n"},
                  {"platform", "Platform id, e.g. windows-x64, macos-arm64 (required)", "id"},
                  {"type", "auto (default), msi, nsis, inno, pkg, qtifw or custom", "type"},
                  {"arg", "Replace the type's default arguments; repeat for each ({file} and {root} are filled in)", "arg"},
                  {"success-code", "Exit code that means success (repeatable; default 0)", "n"}, {"reboot-code", "Exit code that means restart needed (repeatable)", "n"},
                  {"timeout-min", "Give up after this many minutes (default 60)", "n"}, {"root", "Where {root} points", "path"}, {"attended", "The user runs it (installers that sign in or ask questions)"},
                  {"uninstall", "Rollback support: msi is removed with msiexec /x; other types need --uninstall-program"},
                  {"uninstall-program", "Absolute path of the vendor's uninstaller ({root} is filled in)", "path"}, {"uninstall-arg", "Its arguments (repeatable)", "arg"},
                  {"signer-subject", "Vendor certificate subject the file must carry (Windows)", "text"}, {"signer-team", "Apple team id the file must carry (macOS)", "id"},
                  {"license-name", "Licence the installer asks the user to accept", "name"}, {"license-url", "https address of its text", "url"}, {"license-sha256", "SHA-256 of that text", "hex"},
                  {{"o", "output"}, "Write the description here (then: release create --external FILE)", "file"}});
    p.addPositionalArgument("add", "");
    p.addPositionalArgument("file", "the installer file (omit with --url)", "[FILE]");
    if (!p.parse(args) || p.positionalArguments().value(0) != "add" || !p.isSet("output") || !p.isSet("platform") || p.positionalArguments().size() > 2 ||
        (p.positionalArguments().size() == 2) == p.isSet("url")) {
        err() << (p.errorText().isEmpty() ? QString() : "error: " + p.errorText() + "\n")
              << "usage: updraftctl external add (FILE | --url URL) --platform ID [--type T] [--arg A]... [--success-code N]... -o SPEC.json\n";
        return kUsage;
    }
    QString why;
    const QString file = p.positionalArguments().value(1);
    QString typeName = p.value("type").isEmpty() ? QStringLiteral("auto") : p.value("type");
    if (typeName == u"auto") {
        if (file.isEmpty()) { err() << "error: --type is needed with --url (nothing local to look at)\n"; return kUsage; }
        const auto t = InstallerSniffer::typeOf(file, &why);
        if (!t) { err() << "error: " << why << "\n"; return kFail; }
        typeName = QString::fromStdString(InstallerSpec::typeName(*t));
    }
    QJsonObject inst{{"type", typeName}};
    if (!p.values("arg").isEmpty()) inst["args"] = QJsonArray::fromStringList(p.values("arg"));
    for (const char *key : {"success-code", "reboot-code"}) {
        const auto c = codes(p.values(key), &why);
        if (!c) { err() << "error: " << why << "\n"; return kUsage; }
        QJsonArray a;
        for (int v : *c) a.append(v);
        if (!a.isEmpty()) inst[QString::fromLatin1(key).replace(u'-', u'_') + QStringLiteral("s")] = a;
    }
    if (p.isSet("timeout-min")) inst["timeout_min"] = p.value("timeout-min").toInt();
    if (p.isSet("attended")) inst["attended"] = true;
    if (p.isSet("uninstall") || p.isSet("uninstall-program") || p.isSet("uninstall-arg")) {
        QJsonObject u;
        if (p.isSet("uninstall-program")) u["program"] = p.value("uninstall-program");
        if (!p.values("uninstall-arg").isEmpty()) u["args"] = QJsonArray::fromStringList(p.values("uninstall-arg"));
        inst["uninstall"] = u;
    }
    if (p.isSet("root")) inst["root"] = p.value("root");
    if (p.isSet("signer-subject") || p.isSet("signer-team")) inst["signer"] = QJsonObject{{"subject", p.value("signer-subject")}, {"team_id", p.value("signer-team")}};
    if (p.isSet("license-name")) inst["license"] = QJsonObject{{"name", p.value("license-name")}, {"text_url", p.value("license-url")}, {"sha256", p.value("license-sha256")}};
    if (std::string w; !InstallerSpec::fromJson(QtJson::fromQt(inst), &w)) { err() << "error: " << QString::fromStdString(w) << "\n"; return kUsage; }

    QJsonObject spec{{"platform", p.value("platform")}, {"installer", inst}};
    if (!file.isEmpty()) spec["file"] = QFileInfo(file).absoluteFilePath();
    else {
        spec["url"] = p.value("url");
        if (p.isSet("sha256")) spec["sha256"] = p.value("sha256").toLower();
        if (p.isSet("size")) spec["size"] = p.value("size").toLongLong();
    }
    QSaveFile o(p.value("output"));
    if (!o.open(QIODevice::WriteOnly) || o.write(QJsonDocument(spec).toJson()) < 0 || !o.commit()) { err() << "error: cannot write " << p.value("output") << "\n"; return kFail; }
    out() << "wrote " << p.value("output") << " (" << typeName << (file.isEmpty() ? ", pinned to the vendor's address" : ", hosted with the release") << ")\n"
          << "next: updraftctl release create ... --product P --version V --external " << p.value("output") << "\n";
    return kOk;
}

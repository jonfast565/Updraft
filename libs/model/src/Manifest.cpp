#include "updraft/model/Manifest.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

namespace updraft {

namespace {
bool fail(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
    return false;
}

bool isSha256Hex(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(s).hasMatch();
}

bool isSafeAssetName(const QString &s)
{
    return !s.isEmpty() && !s.contains(u'/') && !s.contains(u'\\') && s != u"." && s != u"..";
}

// https, a host, no credentials or fragment: a pinned download is fetched without sending anything but a plain GET.
bool isPinnedUrl(const QString &s)
{
    const QUrl u(s, QUrl::StrictMode);
    const bool loopback = u.scheme() == u"http" && (u.host() == u"127.0.0.1" || u.host() == u"localhost" || u.host() == u"[::1]");   // a local mirror, as with report.url
    return u.isValid() && (u.scheme() == u"https" || loopback) && !u.host().isEmpty() && u.userInfo().isEmpty() && !u.hasFragment() && s.size() <= 2048;
}

struct TypeName { InstallerSpec::Type type; const char *name; };
const TypeName kTypes[] = {{InstallerSpec::Type::Msi, "msi"}, {InstallerSpec::Type::Nsis, "nsis"}, {InstallerSpec::Type::Inno, "inno"},
                           {InstallerSpec::Type::Pkg, "pkg"}, {InstallerSpec::Type::Qtifw, "qtifw"}, {InstallerSpec::Type::Custom, "custom"}};

bool placeholdersKnown(const QString &arg)
{
    static const QRegularExpression brace(QStringLiteral("\\{([^}]*)\\}"));
    for (auto it = brace.globalMatch(arg); it.hasNext();) {
        const QString name = it.next().captured(1);
        if (name != u"file" && name != u"root") return false;
    }
    return true;
}

bool readCodes(const QJsonValue &v, QList<int> *out)
{
    if (v.isUndefined()) return true;
    if (!v.isArray() || v.toArray().size() > 16) return false;
    out->clear();
    for (const QJsonValue &c : v.toArray()) {
        const int code = c.toInt(-1);
        if (!c.isDouble() || code < 0 || code > 65535 || out->contains(code)) return false;
        out->append(code);
    }
    return true;
}
} // namespace

QString InstallerSpec::typeName(Type t)
{
    for (const TypeName &n : kTypes) if (n.type == t) return QString::fromLatin1(n.name);
    return {};
}

std::optional<InstallerSpec::Type> InstallerSpec::typeFromName(const QString &name)
{
    for (const TypeName &n : kTypes) if (name == QLatin1String(n.name)) return n.type;
    return std::nullopt;
}

std::optional<InstallerSpec> InstallerSpec::fromJson(const QJsonObject &o, QString *error)
{
    const auto bad = [&](const QString &why) { fail(error, QStringLiteral("installer: %1").arg(why)); return std::optional<InstallerSpec>(); };
    InstallerSpec s;
    const auto type = typeFromName(o.value(u"type").toString());
    if (!type) return bad(QStringLiteral("unknown type '%1'").arg(o.value(u"type").toString()));
    s.type = *type;
    if (o.contains(u"args")) {
        if (!o.value(u"args").isArray() || o.value(u"args").toArray().size() > kMaxArgs) return bad(QStringLiteral("args must be a list of at most %1 strings").arg(kMaxArgs));
        for (const QJsonValue &a : o.value(u"args").toArray()) {
            const QString arg = a.toString();
            if (!a.isString() || arg.size() > kMaxArgLength || arg.contains(QChar(0))) return bad(QStringLiteral("every argument must be a string of at most %1 characters").arg(kMaxArgLength));
            if (!placeholdersKnown(arg)) return bad(QStringLiteral("unknown placeholder in '%1' (only {file} and {root})").arg(arg));
            s.args << arg;
        }
    }
    const bool fileNeeded = s.type == Type::Msi || s.type == Type::Pkg;   // these run a system tool on the file
    if (fileNeeded && !s.args.isEmpty() && !s.args.join(u' ').contains(u"{file}")) return bad(QStringLiteral("%1 arguments must contain {file}").arg(typeName(s.type)));
    if (!readCodes(o.value(u"success_codes"), &s.successCodes) || s.successCodes.isEmpty()) return bad(QStringLiteral("success_codes must be a list of exit codes"));
    if (!readCodes(o.value(u"reboot_codes"), &s.rebootCodes)) return bad(QStringLiteral("reboot_codes must be a list of exit codes"));
    if (s.type == Type::Msi && !o.contains(u"reboot_codes")) s.rebootCodes = {3010, 1641};
    for (int c : s.rebootCodes) if (s.successCodes.contains(c)) return bad(QStringLiteral("exit code %1 cannot be both success and reboot").arg(c));
    if (o.contains(u"timeout_min")) {
        s.timeoutMinutes = o.value(u"timeout_min").toInt(0);
        if (!o.value(u"timeout_min").isDouble() || s.timeoutMinutes < 1 || s.timeoutMinutes > kMaxTimeoutMinutes) return bad(QStringLiteral("timeout_min must be 1-%1").arg(kMaxTimeoutMinutes));
    }
    if (o.contains(u"attended")) {
        if (!o.value(u"attended").isBool()) return bad(QStringLiteral("attended must be true or false"));
        s.attended = o.value(u"attended").toBool();
    }
    if (o.contains(u"root")) {
        s.root = o.value(u"root").toString();
        if (!o.value(u"root").isString() || s.root.isEmpty() || s.root.size() > 260 || s.root.contains(u"..") || s.root.contains(QChar(0))) return bad(QStringLiteral("root must be a path without '..'"));
    }
    if (o.contains(u"uninstall")) {
        if (!o.value(u"uninstall").isObject()) return bad(QStringLiteral("uninstall must be an object"));
        const QJsonObject g = o.value(u"uninstall").toObject();
        Uninstall u;
        u.program = g.value(u"program").toString();
        if (g.contains(u"program") && (!g.value(u"program").isString() || u.program.isEmpty() || u.program.size() > 260 || u.program.contains(u"..") || u.program.contains(QChar(0)) || !placeholdersKnown(u.program)))
            return bad(QStringLiteral("uninstall program must be a path without '..'"));
        if (g.contains(u"args")) {
            if (!g.value(u"args").isArray() || g.value(u"args").toArray().size() > kMaxArgs) return bad(QStringLiteral("uninstall args must be a list of at most %1 strings").arg(kMaxArgs));
            for (const QJsonValue &a : g.value(u"args").toArray()) {
                const QString arg = a.toString();
                if (!a.isString() || arg.size() > kMaxArgLength || arg.contains(QChar(0)) || !placeholdersKnown(arg)) return bad(QStringLiteral("uninstall arguments must be plain strings (placeholders {file} and {root} only)"));
                u.args << arg;
            }
        }
        if (s.type == Type::Msi && !u.program.isEmpty()) return bad(QStringLiteral("an msi is removed with msiexec; uninstall takes no program"));
        if (s.type == Type::Msi && !u.args.isEmpty() && !u.args.join(u' ').contains(u"{file}")) return bad(QStringLiteral("msi uninstall arguments must contain {file}"));
        if (s.type != Type::Msi && u.program.isEmpty()) return bad(QStringLiteral("uninstall needs the vendor's uninstaller program"));
        s.uninstall = u;
    }
    if (o.contains(u"signer")) {
        const QJsonObject g = o.value(u"signer").toObject();
        Signer sg{g.value(u"subject").toString(), g.value(u"team_id").toString()};
        if (sg.subject.isEmpty() && sg.teamId.isEmpty()) return bad(QStringLiteral("signer needs a subject or a team_id"));
        if (sg.subject.size() > 200 || sg.teamId.size() > 40) return bad(QStringLiteral("signer is too long"));
        s.signer = sg;
    }
    if (o.contains(u"license")) {
        const QJsonObject g = o.value(u"license").toObject();
        License l{g.value(u"name").toString(), g.value(u"text_url").toString(), g.value(u"sha256").toString().toLower()};
        if (l.name.isEmpty() || l.name.size() > 120) return bad(QStringLiteral("license needs a name of up to 120 characters"));
        if (!l.textUrl.isEmpty() && !isPinnedUrl(l.textUrl)) return bad(QStringLiteral("license text_url must be an https address"));
        if (!l.sha256.isEmpty() && !isSha256Hex(l.sha256)) return bad(QStringLiteral("license sha256 is not a SHA-256"));
        s.license = l;
    }
    if (s.type == Type::Custom && s.args.isEmpty() && o.contains(u"args")) return bad(QStringLiteral("custom installers take their arguments from args"));
    return s;
}

QJsonObject InstallerSpec::toJson() const
{
    QJsonObject o{{"type", typeName(type)}, {"timeout_min", timeoutMinutes}};
    if (!args.isEmpty()) o["args"] = QJsonArray::fromStringList(args);
    const auto codes = [](const QList<int> &l) { QJsonArray a; for (int c : l) a.append(c); return a; };
    o["success_codes"] = codes(successCodes);
    if (!rebootCodes.isEmpty() || type == Type::Msi) o["reboot_codes"] = codes(rebootCodes);
    if (!root.isEmpty()) o["root"] = root;
    if (attended) o["attended"] = true;
    if (uninstall) {
        QJsonObject u;
        if (!uninstall->program.isEmpty()) u["program"] = uninstall->program;
        if (!uninstall->args.isEmpty()) u["args"] = QJsonArray::fromStringList(uninstall->args);
        o["uninstall"] = u;
    }
    if (signer) o["signer"] = QJsonObject{{"subject", signer->subject}, {"team_id", signer->teamId}};
    if (license) {
        QJsonObject l{{"name", license->name}};
        if (!license->textUrl.isEmpty()) l["text_url"] = license->textUrl;
        if (!license->sha256.isEmpty()) l["sha256"] = license->sha256;
        o["license"] = l;
    }
    return o;
}

std::optional<Manifest> Manifest::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        fail(error, QStringLiteral("manifest: invalid JSON: %1").arg(pe.errorString()));
        return std::nullopt;
    }
    const QJsonObject o = doc.object();
    Manifest m;

    m.product = o.value(u"product").toString();
    if (m.product.isEmpty()) {
        fail(error, QStringLiteral("manifest: missing product"));
        return std::nullopt;
    }
    const auto v = Version::parse(o.value(u"version").toString());
    if (!v) {
        fail(error, QStringLiteral("manifest: invalid version"));
        return std::nullopt;
    }
    m.version = *v;

    if (o.contains(u"released")) {
        m.released = QDateTime::fromString(o.value(u"released").toString(), Qt::ISODate);
        if (!m.released.isValid()) {
            fail(error, QStringLiteral("manifest: invalid released timestamp"));
            return std::nullopt;
        }
    }
    if (o.contains(u"min_agent")) {
        m.minAgent = Version::parse(o.value(u"min_agent").toString());
        if (!m.minAgent) {
            fail(error, QStringLiteral("manifest: invalid min_agent"));
            return std::nullopt;
        }
    }
    m.notesMarkdown = o.value(u"notes_md").toString();

    const auto range = VersionRange::parse(o.value(u"upgrade_from").toString());
    if (!range) {
        fail(error, QStringLiteral("manifest: invalid upgrade_from"));
        return std::nullopt;
    }
    m.upgradeFrom = *range;
    m.downgradeAllowed = o.value(u"downgrade_allowed").toBool(false);   // opt-in: gates manual downgrades only
    m.undoAllowed = o.value(u"undo_allowed").toBool(true);              // opt-out: see Manifest.h

    const QJsonArray arts = o.value(u"artifacts").toArray();
    if (arts.isEmpty()) {
        fail(error, QStringLiteral("manifest: no artifacts"));
        return std::nullopt;
    }
    for (const QJsonValue &av : arts) {
        const QJsonObject a = av.toObject();
        Artifact art;
        art.platform = a.value(u"platform").toString();
        art.asset = a.value(u"asset").toString();
        art.url = a.value(u"url").toString();
        if (a.contains(u"installer")) {
            QString why;
            art.installer = InstallerSpec::fromJson(a.value(u"installer").toObject(), &why);
            if (!art.installer) { fail(error, QStringLiteral("manifest: '%1': %2").arg(art.platform, why)); return std::nullopt; }
        }
        art.size = a.value(u"size").toInteger(-1);
        art.sha256 = a.value(u"sha256").toString().toLower();
        art.requiresReboot = a.value(u"requires_reboot").toBool(false);
        for (const QJsonValue &dv : a.value(u"delta_from").toArray()) {
            const QJsonObject d = dv.toObject();
            DeltaRef ref;
            const auto from = Version::parse(d.value(u"version").toString());
            ref.asset = d.value(u"asset").toString();
            ref.size = d.value(u"size").toInteger(-1);
            ref.sha256 = d.value(u"sha256").toString().toLower();
            if (!from || !isSafeAssetName(ref.asset) || ref.size <= 0 || !isSha256Hex(ref.sha256)) {
                fail(error, QStringLiteral("manifest: invalid delta entry for '%1'").arg(art.platform));
                return std::nullopt;
            }
            ref.from = *from;
            if (art.deltaFrom(ref.from)) {
                fail(error, QStringLiteral("manifest: duplicate delta from %1 for '%2'").arg(ref.from.toString(), art.platform));
                return std::nullopt;
            }
            art.deltas.append(ref);
        }
        // A package is a hosted asset. A vendor installer is either a hosted asset or a pinned https url, never both.
        const bool nameOk = art.external() ? (isSafeAssetName(art.asset) != isPinnedUrl(art.url) && (art.asset.isEmpty() || art.url.isEmpty()))
                                           : (isSafeAssetName(art.asset) && art.url.isEmpty());
        if (art.platform.isEmpty() || !nameOk || art.size <= 0 || !isSha256Hex(art.sha256) || (art.external() && !a.value(u"delta_from").toArray().isEmpty())) {
            fail(error, QStringLiteral("manifest: invalid artifact entry for '%1'").arg(art.platform));
            return std::nullopt;
        }
        if (m.artifactFor(art.platform)) {
            fail(error, QStringLiteral("manifest: duplicate platform '%1'").arg(art.platform));
            return std::nullopt;
        }
        m.artifacts.append(art);
    }
    return m;
}

const Artifact *Manifest::artifactFor(const QString &platformId) const
{
    for (const Artifact &a : artifacts)
        if (a.platform == platformId)
            return &a;
    return nullptr;
}

} // namespace updraft

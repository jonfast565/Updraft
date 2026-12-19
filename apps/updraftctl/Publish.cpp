#include <QTemporaryDir>
#include "updraft/core/Result.h"
#include "updraft/core/QtText.h"
#include "updraft/github/ReleaseSource.h"
#include "Publish.h"
#include "Fleet.h"
#include "External.h"

#include <QJsonArray>

#include "updraft/core/Crypto.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/package/Delta.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/publish/SigningKey.h"
#include "updraft/publish/GitHubPublisher.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/PolicyEditor.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextStream>

using namespace updraft;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 3;
QTextStream &out() { static QTextStream s(stdout); return s; }
QTextStream &err() { static QTextStream s(stderr); return s; }

QByteArray readFile(const QString &p, bool *ok = nullptr)
{
    QFile f(p);
    const bool o = f.open(QIODevice::ReadOnly);
    if (ok) *ok = o;
    return o ? f.readAll() : QByteArray();
}

// Atomic write (tmp + rename) so a crash never leaves a half-written policy or key.
bool writeFileAtomic(const QString &path, const QByteArray &data, bool secret, QString *why)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { *why = f.errorString(); return false; }
    if (secret) f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    if (!f.commit()) { *why = f.errorString(); return false; }
    return true;
}

std::optional<QByteArray> loadSecretKey(const QCommandLineParser &p)
{
    const auto r = publish::SigningKey::load(p.isSet("key") ? p.value("key").toStdString() : std::string());
    if (!r.ok()) { err() << "error: " << QString::fromStdString(r.error) << "\n"; return std::nullopt; }
    return QtBytes::fromStd(r.key);
}

bool writeStaticRelease(const QString &root, const QString &product, const QString &tag, const QMap<QString, QString> &files, QString *why)
{
    std::map<std::string, std::string> f;
    for (auto it = files.cbegin(); it != files.cend(); ++it) f[it.key().toStdString()] = it.value().toStdString();
    std::string e;
    const bool ok = StaticLayout::writeRelease(root.toStdString(), product.toStdString(), tag.toStdString(), f, &e);
    if (!ok && why) *why = QString::fromStdString(e);
    return ok;
}

GitHubConfig githubConfig(const QCommandLineParser &p)
{
    GitHubConfig c;
    if (p.isSet("api")) c.apiBase = p.value("api").toStdString();
    c.token = (p.isSet("token") ? p.value("token") : qEnvironmentVariable("GITHUB_TOKEN")).toStdString();
    return c;
}

// One file of a repository, read on a local loop with the curl backend.
base::Result<FetchedFile> fetchRepoFile(const QCommandLineParser &p, const QString &path, const QString &ref)
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    GitHubClient gh(githubConfig(p), http);
    std::optional<base::Result<FetchedFile>> res;
    gh.fetchFile(RepoRef::parse(p.value("repo").toStdString()), path.toStdString(), ref.toStdString(), {}, [&](base::Result<FetchedFile> r) {
        res.emplace(std::move(r));
        loop.stop();
    });
    if (!res) loop.run();
    return std::move(*res);
}

// What the publisher needs from the same options (std types).
publish::GitHubPublisher publisher(const QCommandLineParser &p)
{
    const GitHubConfig c = githubConfig(p);
    publish::GitHubPublisher::Config pc;
    pc.apiBase = c.apiBase;
    pc.token = c.token;
    pc.userAgent = c.userAgent;
    return publish::GitHubPublisher(std::move(pc));
}

publish::GitHubPublisher::Repo publishRepo(const RepoRef &r) { return {r.owner, r.repo}; }

const QCommandLineOption kKey{"key", "Ed25519 secret key file (or UPDRAFT_SIGNING_KEY)", "file"};
const QCommandLineOption kToken{"token", "GitHub token (default: $GITHUB_TOKEN; prefer the environment variable)", "token"};
const QCommandLineOption kApi{"api", "GitHub API base URL (GitHub Enterprise: https://host/api/v3)", "url"};
const QCommandLineOption kRepo{"repo", "owner/repo", "owner/repo"};

bool parse(QCommandLineParser &p, const QStringList &args, int minPos, int maxPos)
{
    p.addHelpOption();
    if (!p.parse(args)) { err() << "error: " << p.errorText() << "\n"; return false; }
    if (p.isSet("help")) { out() << p.helpText(); return false; }
    const int n = p.positionalArguments().size();
    if (n < minPos || n > maxPos) { err() << "error: wrong number of arguments\n" << p.helpText(); return false; }
    return true;
}
} // namespace

// ------------------------------------------------------------------------------------------------ keygen
int cmdKeygen(const QStringList &args)
{
    QCommandLineParser p;
    p.addOption({"out", "Write PREFIX.key (secret, mode 0600) and PREFIX.pub", "prefix"});
    if (!parse(p, args, 0, 0)) return kUsage;
    if (!p.isSet("out")) { err() << "error: keygen needs --out PREFIX (the secret key is never printed)\n"; return kUsage; }
    const QString prefix = p.value("out");
    if (QFileInfo::exists(prefix + ".key") || QFileInfo::exists(prefix + ".pub")) { err() << "error: " << prefix << ".key/.pub already exist; refusing to overwrite a signing key\n"; return kFail; }
    const auto kp = crypto::generateKeyPair();
    QString why;
    if (!writeFileAtomic(prefix + ".key", crypto::toBase64(kp.secretKey).toUtf8() + "\n", true, &why) ||
        !writeFileAtomic(prefix + ".pub", crypto::toBase64(kp.publicKey).toUtf8() + "\n", false, &why)) { err() << "error: " << why << "\n"; return kFail; }
    out() << "public key (put this in the agent config as \"public_key\"):\n" << crypto::toBase64(kp.publicKey) << "\n"
          << "secret key written to " << prefix << ".key — keep it offline/in a secret store; anyone holding it can push software to every machine.\n";
    return kOk;
}

// ------------------------------------------------------------------------------------------------ release create
int cmdRelease(const QStringList &args)
{
    if (args.size() < 2 || args[1] != "create") { err() << "usage: updraftctl release create (--repo O/R | --to dir:PATH) [--tag vX.Y.Z] --key FILE PKG.upkg...\n"; return kUsage; }
    QCommandLineParser p;
    p.addOptions({kRepo, kKey, kToken, kApi, {"tag", "Release tag (default: v<version>)", "tag"}, {"title", "Release title", "text"},
                  {"notes-file", "Markdown release notes", "file"}, {"prerelease", "Mark as a prerelease"},
                  {"min-agent", "Minimum agent version", "semver"}, {"upgrade-from", "Version range allowed to upgrade, e.g. >=1.0.0", "range"},
                  {"allow-downgrade", "Allow installing this version manually over a newer one (policy recalls never need it)"},
                  {"no-downgrade", "The default; accepted for older scripts"},
                  {"no-undo", "Machines that update to this version may not go back to the one they had before without that version's --allow-downgrade (use when it changes data one way)"}, {"requires-reboot", "Mark artifacts as requiring a reboot"},
                  {"released", "ISO-8601 release time (for reproducible output)", "time"},
                  {"product", "Product name (needed when the release has only vendor installers)", "name"}, {"version", "Version (same)", "x.y.z"},
                  {"external", "SPEC.json from `updraftctl external add`: publish a vendor installer (repeatable)", "file"},
                  {"delta", "FROMVERSION=FILE.udelta: upgrade shortcut from an older version (repeatable)", "spec"},
                  {"out-dir", "Instead of uploading, write manifest.json(+.sig) here", "dir"},
                  {"to", "Publish to a static host folder instead of GitHub: dir:PATH (then copy PATH to your HTTPS server or bucket)", "target"}});
    p.addPositionalArgument("create", "");
    p.addPositionalArgument("packages", ".upkg files, one per platform", "PKG...");
    if (!parse(p, args, 1, 64)) return kUsage;
    const auto key = loadSecretKey(p);
    if (!key) return kUsage;
    const QStringList pos = p.positionalArguments().mid(1);
    if (pos.isEmpty() && !p.isSet("external")) { err() << "error: give at least one package or --external SPEC.json\n"; return kUsage; }

    publish::ManifestInput in;
    in.packages = QtText::toStd(pos);
    in.product = p.value("product").toStdString();
    in.version = p.value("version").toStdString();
    std::string externalWhy;
    out().flush();
    const auto externals = ExternalCommand::load(QtText::toStd(p.values("external")), &externalWhy);
    if (!externals) { err() << "error: " << QString::fromStdString(externalWhy) << "\n"; return kFail; }
    in.externals = *externals;
    QStringList hostedExternals;   // installer files that travel with the release
    for (const auto &e : in.externals) if (!e.file.empty()) hostedExternals << QString::fromStdString(e.file);
    in.notesMarkdown = p.isSet("notes-file") ? readFile(p.value("notes-file")).toStdString() : std::string();
    in.minAgent = p.value("min-agent").toStdString();
    in.upgradeFrom = p.value("upgrade-from").toStdString();
    in.downgradeAllowed = p.isSet("allow-downgrade") && !p.isSet("no-downgrade");
    in.undoAllowed = !p.isSet("no-undo");
    in.requiresReboot = p.isSet("requires-reboot");
    in.released = p.value("released").toStdString();
    for (const QString &spec : p.values("delta")) {
        const int eq = spec.indexOf(u'=');
        if (eq <= 0) { err() << "error: --delta expects FROMVERSION=FILE.udelta\n"; return kUsage; }
        in.deltas.push_back({spec.left(eq).toStdString(), spec.mid(eq + 1).toStdString()});
    }
    const auto builtStd = publish::ManifestBuilder::build(in, QtBytes::view(*key));
    if (!builtStd) { err() << "error: " << QString::fromStdString(builtStd.error().message) << "\n"; return kFail; }
    const struct { QString product, version; QByteArray json, signature; QStringList assetNames, deltaNames; } builtQt{
        QString::fromStdString(builtStd->product), QString::fromStdString(builtStd->version), QtBytes::fromStd(builtStd->json),
        QtBytes::fromStd(builtStd->signature), QtText::fromStd(builtStd->assetNames), QtText::fromStd(builtStd->deltaNames)};
    const auto *built = &builtQt;
    const QString tag = p.isSet("tag") ? p.value("tag") : "v" + built->version;

    if (p.isSet("out-dir")) {
        QDir().mkpath(p.value("out-dir"));
        QString why;
        if (!writeFileAtomic(p.value("out-dir") + "/manifest.json", built->json, false, &why) || !writeFileAtomic(p.value("out-dir") + "/manifest.json.sig", built->signature, false, &why)) { err() << "error: " << why << "\n"; return kFail; }
        out() << "wrote manifest for " << built->product << " " << built->version << " (" << built->assetNames.size() << " artifact(s)) to " << p.value("out-dir") << "\n";
        return kOk;
    }
    if (p.isSet("to")) {
        const QString to = p.value("to");
        if (!to.startsWith(u"dir:") || to.size() <= 4) { err() << "error: --to expects dir:PATH\n"; return kUsage; }
        const QString root = to.mid(4);
        // Packages and deltas first, the manifest last: an agent never sees a release before its files are there.
        QMap<QString, QString> files;
        for (const QString &path : pos + hostedExternals) files.insert(QFileInfo(path).fileName(), path);
        for (const auto &d : in.deltas) files.insert(QFileInfo(QString::fromStdString(d.second)).fileName(), QString::fromStdString(d.second));
        QString why;
        if (!writeStaticRelease(root, built->product, tag, files, &why)) { err() << "error: " << why << "\n"; return kFail; }
        QTemporaryDir tmp;
        if (!tmp.isValid() || !writeFileAtomic(tmp.filePath("manifest.json"), built->json, false, &why) || !writeFileAtomic(tmp.filePath("manifest.json.sig"), built->signature, false, &why) ||
            !writeStaticRelease(root, built->product, tag, {{"manifest.json", tmp.filePath("manifest.json")}, {"manifest.json.sig", tmp.filePath("manifest.json.sig")}}, &why)) {
            err() << "error: " << why << "\n";
            return kFail;
        }
        out() << "released " << built->product << " " << built->version << " to " << QDir(root).absoluteFilePath(QString::fromStdString(StaticLayout::releaseDir(built->product.toStdString(), tag.toStdString()))) << "\n"
              << "next: updraftctl policy promote " << built->product << " " << built->version << " --file " << QDir(root).absoluteFilePath("channels.json") << " --channel stable ...\n"
              << "      then copy " << root << " to the server (agents: \"source\": {\"kind\": \"https\", \"url\": ...})\n";
        return kOk;
    }
    if (!p.isSet("repo")) { err() << "error: --repo (or --to dir:PATH, or --out-dir) required\n"; return kUsage; }
    const RepoRef repo = RepoRef::parse(p.value("repo").toStdString());
    if (!repo.isValid()) { err() << "error: --repo must be owner/repo\n"; return kUsage; }
    const GitHubConfig cfg = githubConfig(p);
    if (cfg.token.empty()) { err() << "error: a GitHub token with write access is required (set GITHUB_TOKEN)\n"; return kUsage; }
    publish::GitHubPublisher pub = publisher(p);
    const auto rel = pub.createRelease(publishRepo(repo), tag.toStdString(), p.value("title").toStdString(), in.notesMarkdown, p.isSet("prerelease"));
    if (!rel) { err() << "error: " << QString::fromStdString(rel.error().message) << "\n"; return kFail; }
    // Packages first; the manifest goes last, so a release is never "visible" to agents before its artifacts exist.
    QStringList uploads = pos + hostedExternals;
    for (const auto &d : in.deltas) uploads << QString::fromStdString(d.second);
    for (const QString &path : uploads) {
        bool ok = false;
        const QByteArray data = readFile(path, &ok);
        if (!ok) { err() << "error: cannot read " << path << "\n"; return kFail; }
        out() << "uploading " << QFileInfo(path).fileName() << " (" << data.size() << " bytes)…\n";
        const auto up = pub.uploadAsset(*rel, QFileInfo(path).fileName().toStdString(), QtBytes::view(data));
        if (!up) { err() << "error: " << QString::fromStdString(up.error().message) << "\n(the release " << tag << " was created but is incomplete; delete it on GitHub and retry)\n"; return kFail; }
    }
    for (const auto &[name, bytes] : {std::pair{QString("manifest.json"), built->json}, std::pair{QString("manifest.json.sig"), built->signature}}) {
        const auto up = pub.uploadAsset(*rel, name.toStdString(), QtBytes::view(bytes));
        if (!up) { err() << "error: " << QString::fromStdString(up.error().message) << "\n(the release " << tag << " is incomplete; delete it on GitHub and retry)\n"; return kFail; }
    }
    out() << "released " << built->product << " " << built->version << " as " << repo.toString() << "@" << tag << "\n"
          << "next: updraftctl policy promote " << built->product << " " << built->version << " --channel stable --rollout 10 ...\n";
    return kOk;
}

// ------------------------------------------------------------------------------------------------ delta
int cmdSignPackage(const QStringList &args)
{
    QCommandLineParser p;
    p.addOptions({kKey, {{"o", "output"}, "Signature file (default: PACKAGE.sig)", "file"}});
    p.addPositionalArgument("package", ".upkg to sign");
    if (!parse(p, args, 1, 1)) return kUsage;
    const auto key = loadSecretKey(p);
    if (!key) return kUsage;
    const QString pkgPath = p.positionalArguments()[0];
    QFile f(pkgPath);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !h.addData(&f)) { err() << "error: cannot read " << pkgPath << "\n"; return kFail; }
    const QByteArray sig = QtBytes::fromStd(pkg::PackageSignature::sign((QString::fromLatin1(h.result().toHex())).toStdString(), f.size(), QtBytes::view(*key)));
    const QString outPath = p.isSet("output") ? p.value("output") : pkgPath + ".sig";
    QString why;
    if (sig.isEmpty() || !writeFileAtomic(outPath, sig, false, &why)) { err() << "error: cannot write " << outPath << " " << why << "\n"; return kFail; }
    out() << "wrote " << outPath << " (installers with this publisher key accept " << pkgPath << " only together with it;\n"
          << "updraftctl sfx embeds it automatically)\n";
    return kOk;
}

int cmdDelta(const QStringList &args)
{
    QCommandLineParser p;
    p.addOptions({{{"o", "output"}, "Output .udelta file", "file"}, {"level", "zstd level (default 19)", "n"}});
    p.addPositionalArgument("old", "package the agents already have");
    p.addPositionalArgument("new", "package to build the delta for");
    if (!parse(p, args, 2, 2)) return kUsage;
    if (!p.isSet("output")) { err() << "error: delta needs -o\n"; return kUsage; }
    const QStringList pos = p.positionalArguments();
    const auto d = pkg::Delta::make(QString(pos[0]).toStdString(), QString(pos[1]).toStdString(), QString(p.value("output")).toStdString(), p.isSet("level") ? p.value("level").toInt() : 19);
    if (!d) { err() << "error: " << d.error().message << "\n"; return kFail; }
    out() << "wrote " << p.value("output") << " (" << QFileInfo(p.value("output")).size() << " bytes; the full package is " << QFileInfo(pos[1]).size() << ")\n"
          << "attach it with: updraftctl release create ... --delta <old version>=" << p.value("output") << " " << pos[1] << "\n";
    return kOk;
}

// ------------------------------------------------------------------------------------------------ policy
namespace {
Result<QByteArray> fetchPolicy(const QCommandLineParser &p)
{
    if (!QFileInfo::exists(p.value("file"))) return QByteArray();   // first promotion creates the file
    bool ok = false;
    const QByteArray b = readFile(p.value("file"), &ok);
    if (!ok) return Error{Error::Kind::Io, QStringLiteral("cannot read %1").arg(p.value("file"))};
    return b;
}
} // namespace

int cmdPolicy(const QStringList &args)
{
    QCommandLineParser p;
    p.addOptions({{"file", "Local policy file (default mode; writes FILE and FILE.sig)", "file"}, kRepo, kKey, kToken, kApi,
                  {"path", "Policy path in the repo", "path"}, {"ref", "Branch", "branch"},
                  {"push", "Write the signed policy back to --repo (contents API)"},
                  {"pubkey", "Verify the existing policy's signature with this public key (base64 or file) before editing", "key"},
                  {"channel", "Channel (default: stable)", "name"}, {"rollout", "Rollout percent 0..100", "pct"},
                  {"to", "Fallback version for `recall`", "version"}, {"platform", "Platform id for `override`", "id"},
                  {"message", "Commit message for --push", "text"},
                  {"install-at", "promote/schedule: not before this date and time (2026-12-20T02:00 = each machine's local time; add Z or +01:00 for one moment everywhere); machines download at once", "time"},
                  {"predownload", "promote: machines outside the rollout download the target too and hold it (--predownload=off turns it off)", "on|off"},
                  {"force-after", "promote: hours after which a held release installs without approval (-1 = never)", "hours"},
                  {"group", "schedule/clear-schedule: the host group", "name"},
                  {"days", "schedule: weekly slot days, e.g. sat,sun (default: every day)", "list"},
                  {"at", "schedule: weekly slot start HH:mm", "time"},
                  {"duration", "schedule: weekly slot length in minutes (default 120)", "min"},
                  {"fleet-server", "promote/rollout: check the fleet server first and warn when the newest version fails too often", "url"},
                  {"fleet-token", "Admin token for --fleet-server (or UPDRAFT_FLEET_TOKEN)", "token"},
                  {"max-failure-rate", "With --fleet-server: the failure rate that triggers the warning (default 0.05)", "rate"}});
    p.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsOptions);
    p.addPositionalArgument("action", "show | promote | rollout | recall | unrecall | pin | unpin | override | clear-override | next | schedule | clear-schedule", "ACTION");
    p.addPositionalArgument("args", "PRODUCT [VERSION|KEY]...", "...");
    if (!parse(p, args, 1, 6)) return kUsage;
    const QStringList pos = p.positionalArguments();
    const QString action = pos[0];
    const bool remote = !p.isSet("file");
    if (remote && !p.isSet("repo")) { err() << "error: give --file FILE (local) or --repo owner/repo\n"; return kUsage; }
    const QString path = p.isSet("path") ? p.value("path") : "channels.json";
    const QString channel = p.isSet("channel") ? p.value("channel") : QStringLiteral("stable");
    const QString ref = p.isSet("ref") ? p.value("ref") : QStringLiteral("main");

    const auto cur = [&]() -> Result<QByteArray> {
        if (!remote) return fetchPolicy(p);
        const auto res = fetchRepoFile(p, path, ref);
        if (!res) return res.error().kind == base::Error::Kind::NotFound ? Result<QByteArray>(QByteArray()) : Result<QByteArray>(Error(res.error()));
        return QByteArray::fromStdString(res->bytes);
    }();
    if (!cur) { err() << "error: " << cur.error().message << "\n"; return kFail; }

    if (p.isSet("pubkey") && !cur->isEmpty()) {
        QByteArray pk = p.value("pubkey").toUtf8();
        if (QFileInfo::exists(p.value("pubkey"))) pk = readFile(p.value("pubkey"));
        QByteArray sig;
        if (!remote) sig = readFile(p.value("file") + ".sig");
        else {
            if (const auto res = fetchRepoFile(p, path + ".sig", ref)) sig = QByteArray::fromStdString(res->bytes);
        }
        if (const QString bad = QtBytes::text(SignedDocument::verify(QtBytes::view(*cur), QtBytes::view(sig), QtBytes::view(pk))); !bad.isEmpty()) { err() << "error: the current policy does not verify: " << bad << "\n"; return kFail; }
    }
    auto editor = publish::PolicyEditor::parse(QtBytes::view(*cur));
    if (!editor) { err() << "error: " << QString::fromStdString(editor.error().message) << "\n"; return kFail; }

    if (action == "show") { out() << (cur->isEmpty() ? QByteArray("(no policy yet)\n") : *cur); return kOk; }

    const QStringList a = pos.mid(1);
    // Before widening a rollout, look at how it is going. This only warns: the publisher decides.
    if ((action == "promote" || action == "rollout") && p.isSet("fleet-server") && !a.isEmpty()) {
        std::string why;
        const std::string token = FleetCommand::tokenOr(p.value("fleet-token").toStdString());
        const auto s = FleetCommand::summary(p.value("fleet-server").toStdString(), token, a[0].toStdString(), channel.toStdString(), 7, &why);
        if (!s) err() << "warning: could not check the fleet: " << QString::fromStdString(why) << "\n";
        else
            for (const base::Json &pv : (*s)["products"].array()) {
                bool above = false;
                const QString line = QString::fromStdString(
                    FleetCommand::newestVersionLine(pv, p.isSet("max-failure-rate") ? p.value("max-failure-rate").toDouble() : 0.05, &above));
                if (above) err() << "warning: " << a[0] << " " << line << "; check `updraftctl fleet status` before going further\n";
                else if (!line.isEmpty()) out() << "fleet: " << line << "\n";
            }
    }
    std::string msg;
    const auto S = [](const QString &q) { return q.toStdString(); };
    auto need = [&](int n) { if (a.size() < n) { msg = "not enough arguments for '" + S(action) + "'"; return false; } return true; };
    if (action == "promote") {
        if (need(2)) {
            msg = editor->promote(S(a[0]), S(channel), S(a[1]), p.isSet("rollout") ? p.value("rollout").toInt() : 100);
            if (msg.empty() && (p.isSet("install-at") || p.isSet("predownload") || p.isSet("force-after"))) {
                publish::PolicyEditor::ChannelOptions o;
                if (p.isSet("install-at")) o.installAt = S(p.value("install-at"));
                if (p.isSet("predownload")) o.predownload = p.value("predownload") != u"off";
                if (p.isSet("force-after")) o.forceAfterHours = p.value("force-after").toInt();
                const std::vector<std::string> promoteWarnings = editor->warnings();
                msg = editor->setChannelOptions(S(a[0]), S(channel), o);
                if (msg.empty()) for (const std::string &w : promoteWarnings) err() << "warning: " << QString::fromStdString(w) << "\n";
            }
        }
    }
    else if (action == "next") { if (need(2)) { publish::PolicyEditor::ChannelOptions o; o.next = a[1] == u"-" ? std::string() : S(a[1]); msg = editor->setChannelOptions(S(a[0]), S(channel), o); } }
    else if (action == "schedule") {
        if (need(1) && !p.isSet("group")) msg = "schedule needs --group";
        else if (need(1)) {
            base::Json s;
            if (p.isSet("install-at")) s.set("install_at", S(p.value("install-at")));
            if (p.isSet("at")) s.set("at", S(p.value("at")));
            if (p.isSet("days")) { base::Json d = base::Json::Array(); for (const QString &x : p.value("days").split(u',', Qt::SkipEmptyParts)) d.push(S(x)); s.set("days", std::move(d)); }
            if (p.isSet("duration")) s.set("duration_minutes", p.value("duration").toInt());
            if (s.isNull()) s = base::Json::Object();
            msg = editor->setSchedule(S(a[0]), S(p.value("group")), s);
        }
    }
    else if (action == "clear-schedule") { if (need(1) && !p.isSet("group")) msg = "clear-schedule needs --group"; else if (need(1)) msg = editor->clearSchedule(S(a[0]), S(p.value("group"))); }
    else if (action == "rollout") { if (need(2)) msg = editor->setRollout(S(a[0]), S(channel), a[1].toInt()); }
    else if (action == "recall") { if (need(2)) msg = editor->recall(S(a[0]), S(a[1]), S(p.value("to"))); }
    else if (action == "unrecall") { if (need(2)) msg = editor->unrecall(S(a[0]), S(a[1])); }
    else if (action == "pin") { if (need(3)) msg = editor->pin(S(a[0]), S(a[1]), S(a[2])); }
    else if (action == "unpin") { if (need(2)) msg = editor->unpin(S(a[0]), S(a[1])); }
    else if (action == "override") { if (need(2) && !p.isSet("platform")) msg = "override needs --platform"; else if (need(2)) msg = editor->setPlatformOverride(S(a[0]), S(p.value("platform")), S(channel), S(a[1])); }
    else if (action == "clear-override") { if (need(1) && !p.isSet("platform")) msg = "clear-override needs --platform"; else if (need(1)) msg = editor->clearPlatformOverride(S(a[0]), S(p.value("platform")), S(channel)); }
    else { err() << "error: unknown policy action '" << action << "'\n"; return kUsage; }
    if (!msg.empty()) { err() << "error: " << QString::fromStdString(msg) << "\n"; return kFail; }
    for (const std::string &w : editor->warnings()) err() << "warning: " << QString::fromStdString(w) << "\n";

    const auto key = loadSecretKey(p);
    if (!key) return kUsage;
    std::string finishWhy;
    const auto signedPolicy = editor->finish(QtBytes::view(*key), &finishWhy);
    if (!signedPolicy) { err() << "error: " << QString::fromStdString(finishWhy) << "\n"; return kFail; }
    struct { QByteArray json, signature; qint64 serial; } sp{QtBytes::fromStd(signedPolicy->json), QtBytes::fromStd(signedPolicy->signature), signedPolicy->serial};
    const auto *s = &sp;
    QString why;

    if (!remote) {
        if (!writeFileAtomic(p.value("file"), s->json, false, &why) || !writeFileAtomic(p.value("file") + ".sig", s->signature, false, &why)) { err() << "error: " << why << "\n"; return kFail; }
        out() << "policy serial " << s->serial << " written to " << p.value("file") << " (+ .sig)\n";
        return kOk;
    }
    if (!p.isSet("push")) { out() << s->json << "\n# not pushed: add --push to publish serial " << s->serial << "\n"; return kOk; }
    publish::GitHubPublisher pub = publisher(p);
    const QString commit = p.isSet("message") ? p.value("message") : QStringLiteral("policy: %1 (serial %2)").arg(action).arg(s->serial);
    // Document first, signature second: between the two writes the pair is momentarily inconsistent, so agents reject
    // the new document (signature mismatch) and keep their last good policy instead of applying an unverified one.
    const RepoRef repo = RepoRef::parse(p.value("repo").toStdString());
    const auto r1 = pub.putFile(publishRepo(repo), path.toStdString(), ref.toStdString(), QtBytes::view(s->json), commit.toStdString());
    if (!r1) { err() << "error: " << QString::fromStdString(r1.error().message) << "\n"; return kFail; }
    const auto r2 = pub.putFile(publishRepo(repo), (path + ".sig").toStdString(), ref.toStdString(), QtBytes::view(s->signature), commit.toStdString());
    if (!r2) { err() << "error: policy written but the signature write failed: " << QString::fromStdString(r2.error().message) << "\nre-run to retry (agents will reject the unsigned update meanwhile)\n"; return kFail; }
    out() << "policy serial " << s->serial << " pushed to " << repo.toString() << "\n";
    return kOk;
}

// ------------------------------------------------------------------------------------------------ verify
int cmdVerify(const QStringList &args)
{
    QCommandLineParser p;
    p.addOptions({{"sig", "Signature file (default: FILE.sig)", "file"}, {"pubkey", "Public key (base64 text or a file)", "key"}});
    p.addPositionalArgument("file", "manifest.json or channels.json");
    if (!parse(p, args, 1, 1)) return kUsage;
    if (!p.isSet("pubkey")) { err() << "error: --pubkey required\n"; return kUsage; }
    const QString path = p.positionalArguments()[0];
    bool ok = false;
    const QByteArray doc = readFile(path, &ok);
    if (!ok) { err() << "error: cannot read " << path << "\n"; return kFail; }
    QByteArray pk = p.value("pubkey").toUtf8();
    if (QFileInfo::exists(p.value("pubkey"))) pk = readFile(p.value("pubkey"));
    const QByteArray sig = readFile(p.isSet("sig") ? p.value("sig") : path + ".sig");
    if (const QString bad = QtBytes::text(SignedDocument::verify(QtBytes::view(doc), QtBytes::view(sig), QtBytes::view(pk))); !bad.isEmpty()) { err() << "FAILED: " << bad << "\n"; return kFail; }
    QString why;
    const QJsonObject o = QJsonDocument::fromJson(doc).object();
    if (o.contains("artifacts")) {
        std::string mwhy;
        const auto m = Manifest::fromJson(QtBytes::view(doc), &mwhy);
        if (!m) { err() << "signature OK, but the manifest is invalid: " << QString::fromStdString(mwhy) << "\n"; return kFail; }
        out() << "OK: manifest for " << QString::fromStdString(m->product) << " " << QString::fromStdString(m->version.toString()) << ", " << qint64(m->artifacts.size()) << " artifact(s), signature valid\n";
    } else if (o.contains("products")) {
        std::string pwhy;
        const auto pol = Policy::fromJson(QtBytes::view(doc), &pwhy);
        if (!pol) { err() << "signature OK, but the policy is invalid: " << QString::fromStdString(pwhy) << "\n"; return kFail; }
        out() << "OK: policy serial " << qint64(pol->serial) << ", " << qint64(pol->products.size()) << " product(s), signature valid\n";
    } else out() << "OK: signature valid (document type not recognised)\n";
    return kOk;
}

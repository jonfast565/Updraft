#include "updraft/setup/SetupSession.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtText.h"
#include "updraft/setup/Elevation.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/package/Sfx.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Undo.h"

#include <optional>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QFile>
#include <QFileInfo>
#include "updraft/core/QtJson.h"

#include <QJsonArray>
#include <set>
#include <QJsonDocument>
#include <QStorageInfo>
#include <QTextStream>

#include <QSet>
#include <QUrl>

namespace updraft::setup {

using namespace uds;

// ---------- activity log lines ----------

QString stepLine(int index, int count, const QString &detail)
{
    if (detail.startsWith(u"DetailPrint")) return {};   // the printed text itself is logged next
    return QStringLiteral("[%1/%2] %3").arg(index + 1).arg(std::max(count, index + 1)).arg(detail);
}

QStringList resultLines(const uds::RunResult &r, bool uninstall)
{
    QStringList l;
    for (const std::string &w : r.warnings) l << QStringLiteral("Warning: %1").arg(QString::fromStdString(w));
    if (r.ok) {
        l << (uninstall ? QStringLiteral("Removal completed (%1 operations).") : QStringLiteral("Installation completed (%1 operations).")).arg(r.opsExecuted);
        if (r.rebootRequired) l << QStringLiteral("A restart is needed to finish replacing files that were in use.");
        for (const std::string &s : r.followUps)
            if (const QString f = QString::fromStdString(s); f.startsWith(u"default-apps "))
                l << QStringLiteral("To open its files by default, choose it in Settings > Default apps (%1).").arg(f.section(u' ', 1));
        return l;
    }
    l << (r.cancelled ? QStringLiteral("Cancelled.") : QStringLiteral("Error: %1").arg(QString::fromStdString(r.error)));
    if (r.rolledBack || r.rollback.entriesUndone > 0) {
        l << QStringLiteral("Rolled back: %1 change(s) undone.").arg(r.rollback.entriesUndone);
        for (const std::string &w : r.rollback.warnings) l << QStringLiteral("Rollback warning: %1").arg(QString::fromStdString(w));
        for (const std::string &i : r.rollback.irreversible) l << QStringLiteral("Could not be undone: %1").arg(QString::fromStdString(i));
    }
    return l;
}

// ---------- LoggingHost ----------

void LoggingHost::write(const QString &line)
{
    if (m_log.isEmpty()) return;
    QFile f(m_log);
    if (!f.open(QIODevice::Append | QIODevice::Text)) return;
    QTextStream(&f) << QDateTime::currentDateTime().toString(Qt::ISODate) << ' ' << (m_redact ? m_redact(line) : line) << '\n';
}

void LoggingHost::detail(const std::string &line)
{
    write(QString::fromStdString(line));
    if (m_inner) m_inner->detail(line);
}

void LoggingHost::progress(int i, int n, const std::string &d)
{
    if (const QString l = stepLine(i, n, QString::fromStdString(d)); !l.isEmpty()) write(l);
    if (m_inner) m_inner->progress(i, n, d);
}

std::string LoggingHost::messageBox(const std::string &type, const std::string &text, const std::string &sd)
{
    const std::string answer = m_inner ? m_inner->messageBox(type, text, sd) : sd;
    write(QStringLiteral("[%1] %2 -> %3").arg(QString::fromStdString(type), QString::fromStdString(text), QString::fromStdString(answer)));
    return answer;
}

// ---------- SetupSession ----------

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }
constexpr const char *kRecordDir = ".updraft";

QJsonArray logToJson(const InstallLog &log) { return QtJson::toQt(InstallLogEntry::toJson(log)).toArray(); }
InstallLog logFromJson(const QByteArray &text) { return InstallLogEntry::fromJsonArray(QtJson::fromQt(QJsonDocument::fromJson(text).array())); }

bool writeAtomic(const QString &path, const QByteArray &data)
{
    // NewOnly (O_EXCL): a link planted under the temporary name is not followed, the open fails instead
    QFile::remove(path + QStringLiteral(".tmp"));
    QFile f(path + QStringLiteral(".tmp"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(data) != data.size()) return false;
    f.close();
    QFile::remove(path);
    return f.rename(path);
}
// Copies and/or hashes in 1 MiB chunks so a large package shows progress: `report` gets 0..1.
bool streamFile(const QString &from, const QString &to, QCryptographicHash *hash, const std::function<void(double)> &report)
{
    QFile in(from);
    if (!in.open(QIODevice::ReadOnly)) return false;
    QFile out(to);
    if (!to.isEmpty() && !out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    const qint64 total = std::max<qint64>(1, in.size());
    QByteArray buf(1 << 20, Qt::Uninitialized);
    qint64 n, done = 0;
    while ((n = in.read(buf.data(), buf.size())) > 0) {
        if (!to.isEmpty() && out.write(buf.constData(), n) != n) return false;
        if (hash) hash->addData(QByteArrayView(buf.constData(), n));
        done += n;
        if (report) report(double(done) / double(total));
    }
    return n == 0;
}
} // namespace

SetupSession::SetupSession(SetupOptions o) : m_options(std::move(o)) {}
SetupSession::~SetupSession() = default;

bool SetupSession::load(QString *err)
{
    if (!m_work.isValid()) { *err = QStringLiteral("cannot create a working directory"); return false; }
    // Work only on a private copy (m_work is 0700): the file given on the command line, or this executable, may be
    // writable by someone else, who could otherwise swap it between the hash check and the extraction.
    const QString pkgPath = m_work.filePath(QStringLiteral("package.upkg"));
    QFile::remove(pkgPath);
    // stages: copy 0-20%, hash 20-35%, unpack 35-100%
    const auto report = [this](double from, double to, const QString &stage) {
        return std::function<void(double)>([this, from, to, stage](double f) { if (m_loadProgress) m_loadProgress(from + (to - from) * std::clamp(f, 0.0, 1.0), stage); });
    };
    if (m_loadProgress) m_loadProgress(0, QStringLiteral("Copying the package"));
    if (m_options.package.isEmpty()) {
        // a macOS setup app (`updraftctl macapp`) carries its package as a resource, inside the signed bundle
        const QString bundled = bundledPackage();
        if (!bundled.isEmpty()) {
            m_options.package = bundled;
            if (m_options.signatureFile.isEmpty() && QFileInfo::exists(bundled + QStringLiteral(".sig"))) m_options.signatureFile = bundled + QStringLiteral(".sig");
            return load(err);
        }
        const auto c = pkg::Sfx::copyPackage(QString(QCoreApplication::applicationFilePath()).toStdString(), QString(pkgPath).toStdString());
        if (!c.ok()) {
            *err = c.error().kind == base::Error::Kind::NotFound ? QStringLiteral("no package given (use --package FILE) and none is embedded in this installer") : QString::fromStdString(c.error().message);
            return false;
        }
    } else if (!streamFile(m_options.package, pkgPath, nullptr, report(0, 0.2, QStringLiteral("Copying the package")))) {
        *err = QStringLiteral("cannot read %1").arg(m_options.package);
        return false;
    }
    {
        QCryptographicHash h(QCryptographicHash::Sha256);
        if (!streamFile(pkgPath, {}, &h, report(0.2, 0.35, QStringLiteral("Checking the package")))) { *err = QStringLiteral("cannot read %1").arg(pkgPath); return false; }
        m_packageSha256 = QString::fromLatin1(h.result().toHex());
    }
    if (!m_options.expectedSha256.isEmpty() && m_packageSha256 != m_options.expectedSha256.toLower()) {
        *err = QStringLiteral("the package's SHA-256 is %1, expected %2: refusing it").arg(m_packageSha256, m_options.expectedSha256);
        return false;
    }
    // Authenticate before extracting: the archive and compression parsers are attack surface.
    m_packageTrust.clear();
    if (!m_options.trustedSha256.isEmpty()) {
        if (m_packageSha256 != m_options.trustedSha256.toLower()) {
            *err = QStringLiteral("the package's SHA-256 is %1, but the signed manifest says %2: refusing it").arg(m_packageSha256, m_options.trustedSha256);
            return false;
        }
        m_packageTrust = QStringLiteral("manifest");
    } else {
        QByteArray key;
        if (!resolveTrustAnchor(builtInPublicKey(), m_options.publicKey, &key, err)) return false;
        if (!key.isEmpty()) {
            QByteArray sig;
            if (!m_options.signatureFile.isEmpty() || !m_options.package.isEmpty()) {
                const QString sigPath = m_options.signatureFile.isEmpty() ? m_options.package + QStringLiteral(".sig") : m_options.signatureFile;
                QFile sf(sigPath);
                if (!sf.open(QIODevice::ReadOnly)) { *err = QStringLiteral("the package is not signed (no %1): refusing it").arg(sigPath); return false; }
                sig = sf.read(64 * 1024 + 1);
            } else {
                const auto s = pkg::Sfx::readSignature(QString(QCoreApplication::applicationFilePath()).toStdString());
                if (!s.ok()) { *err = QString::fromStdString(s.error().message); return false; }
                if (s->empty()) { *err = QStringLiteral("this installer's package is not signed: refusing it"); return false; }
                sig = QtBytes::fromStd(*s);
            }
            const QString why = QtBytes::text(pkg::PackageSignature::verify(QtBytes::view(sig), (m_packageSha256).toStdString(), QFileInfo(pkgPath).size(), QtBytes::view(key)));
            if (!why.isEmpty()) { *err = QStringLiteral("package signature: %1: refusing it").arg(why); return false; }
            m_packageTrust = QStringLiteral("signature");
        }
    }
    const auto unpack = report(0.35, 1.0, QStringLiteral("Unpacking"));
    const auto contents = pkg::Package::extract((pkgPath).toStdString(), (m_work.filePath(QStringLiteral("pkg"))).toStdString(), {}, [&](qint64 d, qint64 t) { unpack(t > 0 ? double(d) / double(t) : 0); });
    if (!contents.ok()) { *err = QString::fromStdString(contents.error().message); return false; }
    m_listing = contents->listing;
    m_payloadDir = QString::fromStdString(contents->payloadDir);
    std::string perr;
    const auto program = Program::parse(contents->installScript, &perr);
    if (!program) { *err = QStringLiteral("install script is invalid: %1").arg(q(perr)); return false; }
    m_program = *program;
    if (!m_options.allowForeignTarget && m_program.target != m_listing.info.platform) {
        *err = QStringLiteral("package is for %1 but its script targets %2").arg(q(m_listing.info.platform), q(m_program.target));
        return false;
    }
    m_installedLog.clear();
    // keep the uninstall script (if any) so the record can use it
    if (!contents->uninstallScript.empty()) {
        if (const auto un = Program::parse(contents->uninstallScript, &perr)) m_uninstallProgram = *un;
    }
    return true;
}

bool SetupSession::loadInstalled(const QString &dir, QString *err)
{
    const QString rec = QDir(dir).filePath(QString::fromLatin1(kRecordDir));
    QFile pf(rec + QStringLiteral("/program.udsc")), lf(rec + QStringLiteral("/install-log.json"));
    if (!pf.open(QIODevice::ReadOnly) || !lf.open(QIODevice::ReadOnly)) {
        *err = QStringLiteral("%1 has no Updraft installation record").arg(dir);
        return false;
    }
    std::string perr;
    const auto program = Program::parse(pf.readAll().toStdString(), &perr);
    if (!program) { *err = QStringLiteral("installation record is invalid: %1").arg(q(perr)); return false; }
    m_program = *program;
    m_installedLog.clear();
    m_installedLog = logFromJson(lf.readAll());
    m_installedDir = QDir::cleanPath(dir);
    return true;
}

QString SetupSession::bundledPackage()
{
#ifdef Q_OS_MACOS
    const QString p = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/setup.upkg"));
    if (QCoreApplication::applicationDirPath().endsWith(QStringLiteral(".app/Contents/MacOS")) && QFileInfo(p).isFile()) return p;
#endif
    return {};
}

bool SetupSession::loadForMaintenance(const QString &dir, Maintenance kind, QString *err)
{
    const QString clean = QDir::cleanPath(dir);
    const QString rec = QDir(clean).filePath(QString::fromLatin1(kRecordDir));
    QFile pf(rec + QStringLiteral("/program.udsc")), lf(rec + QStringLiteral("/install-log.json")), sf(rec + QStringLiteral("/state.json"));
    if (!pf.open(QIODevice::ReadOnly) || !lf.open(QIODevice::ReadOnly)) {
        *err = QStringLiteral("%1 has no Updraft installation record").arg(clean);
        return false;
    }
    std::string perr;
    const auto recorded = Program::parse(pf.readAll().toStdString(), &perr);
    if (!recorded) { *err = QStringLiteral("installation record is invalid: %1").arg(q(perr)); return false; }
    if (!sf.open(QIODevice::ReadOnly)) {
        *err = QStringLiteral("%1 was installed by an older setup that did not record its choices; reinstall it to change or repair it").arg(clean);
        return false;
    }
    const QJsonObject state = QJsonDocument::fromJson(sf.readAll()).object();
    if (m_options.package.isEmpty()) {
        const QString kept = rec + QStringLiteral("/setup.upkg");
        if (!QFileInfo(kept).isFile()) {
            *err = QStringLiteral("this installation keeps no copy of its package; give the package with --package");
            return false;
        }
        m_options.package = kept;
    }
    if (!load(err)) return false;
    if (m_program.product != recorded->product) {
        *err = QStringLiteral("the package is %1, but %2 holds %3").arg(m_program.product, clean, recorded->product);
        return false;
    }
    const InstallLog recordedLog = logFromJson(lf.readAll());
    m_installedLog.insert(m_installedLog.end(), recordedLog.begin(), recordedLog.end());
    m_installedDir = clean;
    m_options.instDir = clean;
    for (const QJsonValue &v : state.value(u"sections").toArray()) m_installedSections << v.toString();
    const QJsonObject answers = state.value(u"answers").toObject();
    for (auto it = answers.begin(); it != answers.end(); ++it)
        if (!m_options.vars.contains(it.key())) m_options.vars.insert(it.key(), it.value().toString());
    m_activationState = state.value(u"activation").toString();
    if (kind == Maintenance::Repair || !m_options.sectionsGiven) {
        m_options.sections = m_installedSections;   // repair: the same choice; modify: where the user starts
        m_options.sectionsGiven = true;
    }
    m_mode = kind == Maintenance::Repair ? QStringLiteral("repair") : QStringLiteral("modify");
    m_prev = q(m_program.version);
    return true;
}

QStringList SetupSession::selectedSections() const
{
    RunOptions o;
    o.selectionGiven = m_options.sectionsGiven;
    QStringList keys;
    for (const SectionIR &s : m_program.sections) {
        bool on = s.required || (!o.selectionGiven && !s.optional);
        for (const QString &k : m_options.sections)
            if (k.compare(q(s.id), Qt::CaseInsensitive) == 0 || k.compare(q(s.name), Qt::CaseInsensitive) == 0) on = true;
        if (on) keys << q(s.id.empty() ? s.name : s.id);
    }
    return keys;
}

QString SetupSession::installDir() const
{
    if (!m_options.instDir.isEmpty()) return m_options.instDir;
    if (!m_installedDir.isEmpty()) return m_installedDir;
    std::string err;
    return q(Interpreter::defaultInstallDir(m_program, runOptions(nullptr), &err));
}

QString SetupSession::licenseText() const
{
    for (const PageIR &p : m_program.pages) {
        if (p.type != "license" || p.args.empty()) continue;
        QFile f(QDir(m_payloadDir).filePath(q(p.args.front())));
        if (f.open(QIODevice::ReadOnly)) return QString::fromUtf8(f.read(1 << 20));
    }
    return {};
}

QString SetupSession::payloadFile(const QString &rel) const
{
    if (rel.isEmpty() || m_payloadDir.isEmpty()) return {};
    const QString root = QDir(m_payloadDir).canonicalPath();
    const QString canon = QFileInfo(QDir(m_payloadDir).filePath(rel)).canonicalFilePath();
    return !root.isEmpty() && canon.startsWith(root + u'/') && QFileInfo(canon).isFile() ? canon : QString();
}

qint64 SetupSession::freeBytes(const QString &dir) const
{
    QString p = dir;
    while (!p.isEmpty() && !QFileInfo::exists(p)) {
        const QString up = QFileInfo(p).absolutePath();
        if (up == p) break;
        p = up;
    }
    const QStorageInfo si(p.isEmpty() ? QDir::rootPath() : p);
    return si.isValid() ? si.bytesAvailable() : -1;
}

bool SetupSession::fillPageAnswers(QString *err)
{
    // /PAGE.id.VAR=value: the page must exist and own the field, and must not contradict --set.
    for (const PageAnswer &a : std::as_const(m_options.pageAnswers)) {
        const PageIR *page = nullptr;
        for (const PageIR &p : m_program.pages)
            if (p.type == "custom" && q(p.id).compare(a.page, Qt::CaseInsensitive) == 0) page = &p;
        if (!page) { if (err) *err = QStringLiteral("/PAGE.%1.%2: the script has no custom page '%1'").arg(a.page, a.var); return false; }
        const bool owns = std::any_of(page->fields.cbegin(), page->fields.cend(), [&](const FieldIR &f) { return q(f.var) == a.var; });
        if (!owns) { if (err) *err = QStringLiteral("/PAGE.%1.%2: page '%1' has no field %2").arg(q(page->id), a.var); return false; }
        if (m_options.vars.contains(a.var) && m_options.vars.value(a.var) != a.value && !m_pageAnswersApplied) {
            if (err) *err = QStringLiteral("%1 is given twice with different values (--set and /PAGE.%2.%1)").arg(a.var, q(page->id));
            return false;
        }
        m_options.vars.insert(a.var, a.value);
    }
    m_pageAnswersApplied = true;   // the wizard calls this again at install time, after the user may have changed answers
    m_options.pageAnswers.clear();
    for (const PageIR &p : m_program.pages) {
        if (p.type != "custom") continue;
        QSet<QString> hidden;
        for (const FieldIR &f : p.fields) {
            const QString var = q(f.var), showIf = q(f.showIf), def = q(f.def);
            // a field that does not apply (its /if checkbox is off or itself hidden) keeps the script's default, unchecked
            if (!showIf.isEmpty() && (hidden.contains(showIf) || m_options.vars.value(showIf) != u"1")) {
                hidden.insert(var);
                m_options.vars.insert(var, def);
                continue;
            }
            const QString v = m_options.vars.contains(var) ? m_options.vars.value(var) : def;
            std::string norm, why;
            // Defaults may still contain $VARS: validate them by their literal text, which is what a user would see.
            if (!validateField(f, v.toStdString(), &norm, &why)) {
                if (err) *err = QStringLiteral("page '%1': \"%2\" %3").arg(q(p.id), q(f.label), q(why));
                return false;
            }
            m_options.vars.insert(var, q(norm));
        }
    }
    for (const PageIR &p : m_program.pages) {
        if (p.type != "custom" || p.validate.empty()) continue;
        QString why;
        if (!checkPage(p, &why)) { if (err) *err = QStringLiteral("page '%1': %2").arg(q(p.id), why); return false; }
    }
    return true;
}

QString SetupSession::expand(const QString &scriptText) const
{
    return q(Interpreter::expandText(m_program, runOptions(nullptr), scriptText.toStdString()));
}

bool SetupSession::checkPage(const PageIR &page, QString *why) const
{
    if (page.validate.empty()) return true;
    const QString r = q(Interpreter::checkPage(m_program, runOptions(nullptr), page.validate));
    if (r.isEmpty()) return true;
    if (why) *why = r;
    return false;
}

bool SetupSession::offersModify() const
{
    auto scan = [](const std::vector<Instr> &code) {
        return std::any_of(code.cbegin(), code.cend(), [](const Instr &i) { return i.op == "AddUninstallEntry" && i.flags.contains("modify"); });
    };
    for (const SectionIR &s : m_program.sections) if (scan(s.code)) return true;
    for (const Function &f : m_program.functions) if (scan(f.code)) return true;
    return false;
}

bool SetupSession::needsElevation() const { return m_program.execLevel == "admin" && !Elevation::isElevated(); }

// ---------- license activation ----------

std::vector<RequirementStatus> SetupSession::requirements() const
{
    return Interpreter::checkRequirements(m_program, runOptions(nullptr));
}

QString SetupSession::activationKey() const { return m_options.vars.value(QString::fromStdString(activation().keyVar)).trimmed(); }

bool SetupSession::activationPending() const
{
    return activation().enabled() && m_mode == u"install" && (m_activatedKey.isEmpty() || m_activatedKey != activationKey());
}

ActivationClient::Request SetupSession::activationRequest() const
{
    ActivationClient::Request r;
    const uds::ActivationIR &a = activation();
    r.url = a.url;
    r.product = m_program.product;
    r.version = m_program.version;
    r.key = activationKey().toStdString();
    r.platform = m_program.target;
    r.language = language().toStdString();
    r.publicKey = a.publicKey;
    r.outVars = a.outVars;
    r.timeoutSec = a.timeoutSec;
    return r;
}

bool SetupSession::acceptActivation(const ActivationOutcome &o, QString *why)
{
    const uds::ActivationIR &a = activation();
    // the server's values replace anything given for these variables (--set cannot pose as the server)
    for (const std::string &s : a.outVars) {
        const auto it = o.values.find(s);
        m_options.vars.insert(QString::fromStdString(s), it == o.values.end() ? QString() : QString::fromStdString(it->second));
    }
    if (o.status == ActivationOutcome::Approved) {
        m_activatedKey = activationKey();
        m_activationState = QStringLiteral("online");
        return true;
    }
    if (o.status == ActivationOutcome::Unreachable && a.offlineAllowed) {
        m_activatedKey = activationKey();
        m_activationState = QStringLiteral("offline");
        return true;
    }
    m_activatedKey.clear();
    m_activationState.clear();
    if (why) *why = QString::fromStdString(o.message);
    return false;
}

QString SetupSession::redact(const QString &line) const
{
    const QString key = activation().enabled() ? activationKey() : QString();
    if (key.size() < 4 || !line.contains(key)) return line;
    return QString(line).replace(key, QString::fromStdString(ActivationClient::maskKey(key.toStdString())));
}

RunOptions SetupSession::runOptions(Host *host) const
{
    RunOptions o;
    o.activation = m_activationState.toStdString();
    o.system = m_options.system();
    o.payloadDir = m_payloadDir.toStdString();
    o.instDir = (m_options.instDir.isEmpty() ? m_installedDir : m_options.instDir).toStdString();
    if (m_mode != u"uninstall") {
        // An answer that is still the script's own default is script text ($INSTDIR/data expands); anything the user
        // typed or passed is data: '$' is escaped so it can never reference, or break on, a script variable.
        QHash<QString, QString> defaults;
        for (const PageIR &p : m_program.pages)
            for (const FieldIR &f : p.fields) defaults.insert(q(f.var), q(f.def));
        for (auto it = m_options.vars.cbegin(); it != m_options.vars.cend(); ++it) {
            const auto d = defaults.constFind(it.key());
            o.presetVars[it.key().toStdString()] = (d != defaults.cend() && *d == it.value() ? it.value() : QString(it.value()).replace(u'$', QStringLiteral("$$"))).toStdString();
        }
    }
    o.language = language().toStdString();
    o.fault = m_faults;
    for (const QString &p : m_options.busyPaths) o.fault.busyPaths.push_back(p.toStdString());
    o.commitOnSuccess = m_commitOnSuccess;
    for (const QString &s : m_options.sections) o.selectedSections.push_back(s.toStdString());
    o.selectionGiven = m_options.sectionsGiven;
    o.dryRun = m_options.dryRun;
    o.silent = m_options.silent;
    o.allowForeignTarget = m_options.allowForeignTarget;
    o.host = host;
    o.mode = m_mode.toStdString();
    o.prevVersion = m_prev.toStdString();
    o.journalSink = m_sink;
    o.backupDir = (m_sink ? m_backupDir : (m_work.isValid() ? m_work.filePath(QStringLiteral("backup")) : QString())).toStdString();
    return o;
}

RunResult SetupSession::install(Host *host)
{
    std::unique_ptr<LoggingHost> logging;
    if (!m_options.logFile.isEmpty()) {
        logging = std::make_unique<LoggingHost>(host, m_options.logFile, [this](const QString &l) { return redact(l); });
        host = logging.get();
    }
    {
        QString pageErr;
        if (!fillPageAnswers(&pageErr)) { RunResult bad; bad.error = pageErr.toStdString(); return bad; }
    }
    m_activationFailed = false;
    m_requirementsFailed = false;
    if (!m_program.requirements.empty()) {
        // before the license check and before any op: a computer that cannot run the program installs nothing
        QStringList missing;
        for (const RequirementStatus &st : requirements())
            if (!st.met && !st.willInstall) missing << q(st.message);
        if (!missing.isEmpty()) {
            m_requirementsFailed = true;
            RunResult bad;
            bad.error = QStringLiteral("requirements not met: %1").arg(missing.join(u' ')).toStdString();
            if (logging) logging->finished(bad, false);
            return bad;
        }
    }
    if (activationPending() && !m_options.dryRun) {
        // silent runs (the wizard has done this on the license page): nothing is installed without an approved key
        const QString host_ = QUrl(QString::fromStdString(activation().url)).host();
        if (host) host->detail((QStringLiteral("Activation: checking license %1 with %2").arg(QString::fromStdString(ActivationClient::maskKey(activationKey().toStdString())), host_)).toStdString());
        const ActivationOutcome o = ActivationClient::run(activationRequest());
        QString why;
        if (!acceptActivation(o, &why)) {
            m_activationFailed = true;
            RunResult bad;
            bad.error = QStringLiteral("license activation failed: %1").arg(why).toStdString();
            if (logging) logging->finished(bad, false);
            return bad;
        }
        if (host) host->detail((m_activationState == u"offline" ? QStringLiteral("Activation: server unreachable; installing without activation (/offline allow)")
                                                             : QStringLiteral("Activation: approved")).toStdString());
    }
    RunOptions o = runOptions(host);
    RunResult r;
    if (m_mode == u"modify") {
        const QStringList now = selectedSections();
        QStringList remove, add;
        for (const QString &k : m_installedSections) if (!now.contains(k, Qt::CaseInsensitive)) remove << k;
        for (const QString &k : now) if (!m_installedSections.contains(k, Qt::CaseInsensitive)) add << k;
        if (host) host->detail((remove.isEmpty() && add.isEmpty() ? QStringLiteral("Nothing to change")
                                                                 : QStringLiteral("Modify: adding %1; removing %2").arg(add.isEmpty() ? QStringLiteral("nothing") : add.join(QStringLiteral(", ")),
                                                                                                                        remove.isEmpty() ? QStringLiteral("nothing") : remove.join(QStringLiteral(", ")))).toStdString());
        r = Interpreter::modify(m_program, m_installedLog, QtText::toStd(remove), QtText::toStd(add), o);
    } else {
        r = Interpreter::run(m_program, o);
    }
    if (logging) logging->finished(r, false);
    if (!r.ok || m_options.dryRun) return r;
    if (m_mode == u"repair") {
        // Ops log only what they create, and a repair finds most things in place: keep what the installation had,
        // with this run's entries replacing those for the same target.
        InstallLog merged;
        std::set<std::pair<std::string, std::string>> fresh;
        for (const InstallLogEntry &e : r.installLog) fresh.insert({e.kind, e.target});
        for (const InstallLogEntry &e : m_installedLog)
            if (!fresh.contains({e.kind, e.target})) merged.push_back(e);
        merged.insert(merged.end(), r.installLog.begin(), r.installLog.end());
        r.installLog = std::move(merged);
    }

    // Write the installation record so `--uninstall DIR` works later. A failure here is reported, not fatal:
    // the product is installed, only automatic uninstall is unavailable.
    std::string err;
    const QString dir = q(Interpreter::defaultInstallDir(m_program, o, &err));
    const QString rec = QDir(dir).filePath(QString::fromLatin1(kRecordDir));
    const Program &uninstallProg = m_uninstallProgram.name.empty() && m_uninstallProgram.sections.empty() && m_uninstallProgram.functions.empty() ? m_program : m_uninstallProgram;
    // With a journal the record is part of the run: an uncommitted install (updraft-swap) that is rolled back later must
    // get the previous record back too.
    int recordSeq = 0;
    std::optional<Journal> journal;
    if (m_sink) {
        journal.emplace(*m_sink, m_backupDir.toStdString());
        Undo::List undo;
        if (!QFileInfo::exists(rec)) undo.push_back(Undo::removeDir(rec.toStdString()));   // applied last (undo runs in reverse)
        for (const QString name : {QStringLiteral("program.udsc"), QStringLiteral("install-log.json"), QStringLiteral("activation.json"),
                                   QStringLiteral("state.json"), QStringLiteral("setup.upkg")}) {
            const QString path = rec + u'/' + name;
            if (QFileInfo::exists(path)) {
                const QString backup = QString::fromStdString(journal->newBackupPath(name.toStdString()));
                std::string e;
                if (!Files::copyFileDurable(path.toStdString(), backup.toStdString(), &e)) { r.warnings.push_back(e); continue; }
                undo.push_back(Undo::restoreFile(path.toStdString(), backup.toStdString(), Files::modeOf(path.toStdString())));
            } else {
                undo.push_back(Undo::removeFile(path.toStdString()));
            }
        }
        recordSeq = journal->begin("InstallRecord", {rec.toStdString()}, undo);
    }
    if (!QDir().mkpath(rec) ||
        !writeAtomic(rec + QStringLiteral("/program.udsc"), QByteArray::fromStdString(uninstallProg.dump())) ||
        !writeAtomic(rec + QStringLiteral("/install-log.json"), QJsonDocument(logToJson(r.installLog)).toJson(QJsonDocument::Compact)))
        r.warnings.push_back((QStringLiteral("could not write the installation record in %1; --uninstall will not work").arg(rec)).toStdString());
    // What Modify / Repair need later: the sections and the answers (never the license key).
    {
        QJsonObject answers;
        for (auto it = m_options.vars.cbegin(); it != m_options.vars.cend(); ++it)
            if (it.key() != QString::fromStdString(activation().keyVar)) answers.insert(it.key(), it.value());
        const QJsonObject state{{"sections", QJsonArray::fromStringList(selectedSections())}, {"answers", answers},
                                {"activation", m_activationState}, {"version", q(m_program.version)}};
        if (!writeAtomic(rec + QStringLiteral("/state.json"), QJsonDocument(state).toJson(QJsonDocument::Compact)))
            r.warnings.push_back((QStringLiteral("could not record the installation choices; Modify and Repair will not work")).toStdString());
    }
    // A copy of the package, when the script offers Modify in Add/Remove Programs (the original may be gone by then).
    const QString keptPkg = rec + QStringLiteral("/setup.upkg");
    if (offersModify()) {
        const QString src = m_work.filePath(QStringLiteral("package.upkg"));
        if (QFileInfo(src).canonicalFilePath() != QFileInfo(keptPkg).canonicalFilePath()) {
            QFile::remove(keptPkg + QStringLiteral(".tmp"));
            if (!QFile::copy(src, keptPkg + QStringLiteral(".tmp")) || (QFile::remove(keptPkg), !QFile::rename(keptPkg + QStringLiteral(".tmp"), keptPkg)))
                r.warnings.push_back((QStringLiteral("could not keep a copy of the package; Modify and Repair will need it given with --package")).toStdString());
        }
    } else {
        QFile::remove(keptPkg);
    }
    // What uninstall needs to free this computer's seat: the key's hash only, never the key.
    const QString actFile = rec + QStringLiteral("/activation.json");
    if (!activation().deactivateUrl.empty() && m_activationState == u"online") {
        const QJsonObject a{{"url", QString::fromStdString(activation().deactivateUrl)}, {"key_sha256", QString::fromStdString(ActivationClient::keyHash(m_activatedKey.toStdString()))},
                            {"product", q(m_program.product)}, {"pubkey", QString::fromStdString(activation().publicKey)}, {"timeout", activation().timeoutSec}};
        if (!writeAtomic(actFile, QJsonDocument(a).toJson(QJsonDocument::Compact)))
            r.warnings.push_back((QStringLiteral("could not record the activation; uninstall will not free this computer's seat")).toStdString());
    } else {
        QFile::remove(actFile);   // a reinstall without activation must not free a seat it does not hold
    }
    if (journal) {
        journal->markDone(recordSeq);
        if (m_commitOnSuccess) journal->commit();
    }
    return r;
}

// After a successful uninstall: tell the activation server this computer no longer uses a seat. Best effort:
// the product is gone either way, so a failure is a warning.
void SetupSession::deactivateSeat(Host *host, RunResult *r)
{
    QFile f(QDir(m_installedDir).filePath(QString::fromLatin1(kRecordDir)) + QStringLiteral("/activation.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject a = QJsonDocument::fromJson(f.readAll()).object();
    ActivationClient::Request q;
    q.deactivate = true;
    q.url = a.value(u"url").toString().toStdString();
    q.keySha256 = a.value(u"key_sha256").toString().toStdString();
    q.product = a.value(u"product").toString().toStdString();
    q.publicKey = a.value(u"pubkey").toString().toStdString();
    q.timeoutSec = std::clamp(a.value(u"timeout").toInt(20), 1, 120);
    if (q.url.empty() || q.keySha256.empty()) return;
    if (host) host->detail((QStringLiteral("Activation: freeing this computer's seat with %1").arg(QUrl(QString::fromStdString(q.url)).host())).toStdString());
    const ActivationOutcome o = ActivationClient::run(q);
    if (o.status == ActivationOutcome::Approved) {
        if (host) host->detail((QStringLiteral("Activation: seat freed")).toStdString());
    } else {
        r->warnings.push_back((QStringLiteral("could not free this computer's license seat: %1").arg(QString::fromStdString(o.message))).toStdString());
    }
}

RunResult SetupSession::uninstall(Host *host)
{
    std::unique_ptr<LoggingHost> logging;
    if (!m_options.logFile.isEmpty()) { logging = std::make_unique<LoggingHost>(host, m_options.logFile); host = logging.get(); }
    RunOptions o = runOptions(host);
    o.instDir = m_installedDir.toStdString();
    RunResult r = Interpreter::uninstall(m_program, m_installedLog, o);
    if (r.ok && !m_options.dryRun) deactivateSeat(host, &r);
    if (logging) logging->finished(r, true);
    if (r.ok && !m_options.dryRun) {
        QDir(QDir(m_installedDir).filePath(QString::fromLatin1(kRecordDir))).removeRecursively();   // our own record only
        QDir().rmdir(m_installedDir);                                                                 // only if now empty
    }
    return r;
}

} // namespace updraft::setup

namespace updraft::setup {
QString SetupSession::language() const { return m_options.language.isEmpty() ? QLocale::system().name() : m_options.language; }
QString SetupSession::text(const QString &scriptText) const
{
    return QString::fromStdString(m_program.expandLangText(scriptText.toStdString(), language().toStdString()));
}
} // namespace updraft::setup

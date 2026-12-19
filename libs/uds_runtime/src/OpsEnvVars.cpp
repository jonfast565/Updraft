#include "updraft/core/QtText.h"
#include "updraft/uds/FsUtil.h"
#include "BuiltinOps.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

// Persistent environment changes on macOS/Linux. Each product and scope owns one generated file:
//   user:   <home>/.config/updraft/profile.d/<id>.sh            (sourced from the user's profile)
//   system: <root>/etc/profile.d/updraft-<id>.sh   (Linux)     /   <root>/etc/paths.d/updraft-<id> (macOS, PATH only)
// The file is regenerated from a small model stored in its second line, so every change is idempotent
// and Updraft never has to parse hand-edited shell.
namespace updraft::uds {

namespace {

struct Model {
    QMap<QString, QString> vars;
    QStringList append;
    QStringList prepend;
    bool empty() const { return vars.isEmpty() && append.isEmpty() && prepend.isEmpty(); }
};

QString shQuote(const QString &s)
{
    QString r = s;
    r.replace(u'\'', QStringLiteral("'\\''"));
    return u'\'' + r + u'\'';
}

QString productId(const OpEnv &env)
{
    QString id = env.prog.product.isEmpty() ? QStringLiteral("default") : env.prog.product;
    id.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    return id;
}

struct Backend {
    QString file;
    bool pathsD = false;
};

bool backendFor(OpEnv &env, const QString &scope, bool forPath, Backend *b, QString *err)
{
    const QString os = env.prog.target.section(u'-', 0, 0);
    const QString id = productId(env);
    if (scope == u"user") {
        b->file = QtText::fromStd(env.sys.home) + QStringLiteral("/.config/updraft/profile.d/") + id + QStringLiteral(".sh");
        return true;
    }
    if (scope == u"system") {
        if (os == u"linux") {
            b->file = QtText::fromStd(env.sys.sysRoot) + QStringLiteral("/etc/profile.d/updraft-") + id + QStringLiteral(".sh");
            return true;
        }
        if (os == u"macos") {
            if (!forPath) { *err = QStringLiteral("system-wide environment variables are not supported on macOS (only PATH entries)"); return false; }
            b->file = QtText::fromStd(env.sys.sysRoot) + QStringLiteral("/etc/paths.d/updraft-") + id;
            b->pathsD = true;
            return true;
        }
    }
    *err = scope == u"user" || scope == u"system" ? QStringLiteral("environment changes are not available for target '%1'").arg(env.prog.target)
                                                  : QStringLiteral("scope must be 'user' or 'system', not '%1'").arg(scope);
    return false;
}

Model loadModel(const QString &file)
{
    Model m;
    QByteArray raw;
    QString err;
    if (!fsu::readFileLimited(file, 1 << 20, &raw, &err)) return m;
    for (const QByteArray &line : raw.split('\n')) {
        static const QByteArray prefix = "# updraft-model: ";
        if (!line.startsWith(prefix)) continue;
        const QJsonObject o = QJsonDocument::fromJson(line.mid(prefix.size())).object();
        const QJsonObject vars = o.value(u"vars").toObject();
        for (auto it = vars.begin(); it != vars.end(); ++it) m.vars.insert(it.key(), it.value().toString());
        for (const auto &v : o.value(u"append").toArray()) m.append << v.toString();
        for (const auto &v : o.value(u"prepend").toArray()) m.prepend << v.toString();
        break;
    }
    return m;
}

QByteArray renderShell(const Model &m, const QString &id)
{
    QJsonObject vars;
    for (auto it = m.vars.begin(); it != m.vars.end(); ++it) vars[it.key()] = it.value();
    const QJsonObject model{{"vars", vars}, {"append", QJsonArray::fromStringList(m.append)}, {"prepend", QJsonArray::fromStringList(m.prepend)}};
    QString s = QStringLiteral("# Managed by Updraft for '%1'. Edits are overwritten.\n").arg(id);
    s += QStringLiteral("# updraft-model: ") + QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact)) + u'\n';
    for (auto it = m.vars.begin(); it != m.vars.end(); ++it) s += QStringLiteral("export %1=%2\n").arg(it.key(), shQuote(it.value()));
    for (const QString &d : m.prepend)
        s += QStringLiteral("__updraft_d=%1; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=\"$__updraft_d:$PATH\" ;; esac\n").arg(shQuote(d));
    for (const QString &d : m.append)
        s += QStringLiteral("__updraft_d=%1; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=\"$PATH:$__updraft_d\" ;; esac\n").arg(shQuote(d));
    if (!m.append.isEmpty() || !m.prepend.isEmpty()) s += QStringLiteral("export PATH; unset __updraft_d\n");
    return s.toUtf8();
}

// Journaled write of the generated file; removes it when the model became empty.
bool commit(OpEnv &env, const QString &op, const QStringList &args, const Backend &b, const Model &m, QString *err)
{
    OpOutcome out;
    bool existed = false;
    if (!env.beginWrite(op, args, b.file, &existed, &out)) {
        *err = out.error;      // an injected crash is signalled through env.crashed, checked by the op
        return false;
    }
    if (m.empty()) {
        if (existed) QFile::remove(b.file);
    } else if (b.pathsD) {
        QString text;
        for (const QString &d : m.prepend + m.append) text += d + u'\n';
        if (!fsu::writeFile(b.file, text.toUtf8(), existed ? fsu::modeOf(b.file) : -1, err)) return false;
    } else if (!fsu::writeFile(b.file, renderShell(m, productId(env)), existed ? fsu::modeOf(b.file) : -1, err)) {
        return false;
    }
    env.done();
    return true;
}

OpOutcome translate(bool ok, const QString &err, OpEnv &env)
{
    if (ok) return {};
    if (env.crashed) return env.abortOutcome();
    return OpOutcome::fail(err);
}

Model loadFor(const Backend &b)
{
    if (!b.pathsD) return loadModel(b.file);
    Model m;                                  // paths.d files are a plain list of directories
    QByteArray raw;
    QString ignored;
    if (fsu::readFileLimited(b.file, 1 << 20, &raw, &ignored))
        for (const QString &l : QString::fromUtf8(raw).split(u'\n', Qt::SkipEmptyParts)) m.append << l.trimmed();
    return m;
}

} // namespace

namespace {
// Strategy implementation for macOS and Linux (managed snippet files, see the file comment).
class PosixSnippetBackend : public EnvBackend {
public:
    bool changePath(OpEnv &env, const QString &how, const QString &scope, const QString &dirIn, QString *err) override
        {
        Backend b;
        if (!backendFor(env, scope, true, &b, err)) return false;
        const QString dir = QDir::cleanPath(normalizePath(dirIn));
        if (dir.isEmpty() || dir.contains(u'\n')) { *err = QStringLiteral("invalid PATH entry '%1'").arg(dirIn); return false; }
        Model m = loadFor(b);
        if (how == u"remove") {
            m.append.removeAll(dir);
            m.prepend.removeAll(dir);
        } else {
            if (m.append.contains(dir) || m.prepend.contains(dir)) return true;
            (how == u"prepend" ? m.prepend : m.append) << dir;
        }
        if (!commit(env, QStringLiteral("EnvPath") + how, {scope, dir}, b, m, err)) return false;
        if (how != u"remove") env.logInstall(QStringLiteral("envpath"), dir, scope);
        return true;
    }

    bool changeVar(OpEnv &env, bool set, const QString &scope, const QString &name, const QString &value, QString *err) override
        {
        static const QRegularExpression valid(QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")));
        if (!valid.match(name).hasMatch() || name == u"PATH") {
            *err = QStringLiteral("invalid variable name '%1' (use EnvPath* for PATH)").arg(name);
            return false;
        }
        Backend b;
        if (!backendFor(env, scope, false, &b, err)) return false;
        Model m = loadModel(b.file);
        if (set) m.vars.insert(name, value); else m.vars.remove(name);
        if (!commit(env, set ? QStringLiteral("EnvSet") : QStringLiteral("EnvDelete"), {scope, name}, b, m, err)) return false;
        if (set) env.logInstall(QStringLiteral("envvar"), name, scope);
        return true;
    }

};

} // namespace

namespace {
QMap<QString, EnvBackendFactory> &factories()
{
    static QMap<QString, EnvBackendFactory> f = {
        {QStringLiteral("macos"), [] { return std::make_unique<PosixSnippetBackend>(); }},
        {QStringLiteral("linux"), [] { return std::make_unique<PosixSnippetBackend>(); }},
    };
    return f;
}
} // namespace

void registerEnvBackend(const QString &os, EnvBackendFactory factory) { factories().insert(os, std::move(factory)); }

std::unique_ptr<EnvBackend> makeEnvBackend(const QString &os)
{
    const auto it = factories().constFind(os);
    return it == factories().cend() ? nullptr : (*it)();
}

bool envPathChange(OpEnv &env, const QString &how, const QString &scope, const QString &dir, QString *err)
{
    const auto backend = makeEnvBackend(env.os);
    if (!backend) { *err = QStringLiteral("no environment backend for '%1'").arg(env.os); return false; }
    return backend->changePath(env, how, scope, dir, err);
}

bool envVarChange(OpEnv &env, bool set, const QString &scope, const QString &name, const QString &value, QString *err)
{
    const auto backend = makeEnvBackend(env.os);
    if (!backend) { *err = QStringLiteral("no environment backend for '%1'").arg(env.os); return false; }
    return backend->changeVar(env, set, scope, name, value, err);
}

namespace {
OpOutcome pathOp(OpEnv &env, const OpArgs &a, const QString &how)
{
    QString err;
    const bool ok = envPathChange(env, how, a.a[0], a.a[1], &err);
    return translate(ok, err, env);
}
} // namespace

void registerEnvOps(OpRegistry &m)
{
    m.add(QStringLiteral("envset"), [](OpEnv &env, const OpArgs &a) {
        QString err;
        const bool ok = envVarChange(env, true, a.a[0], a.a[1], a.a[2], &err);
        return translate(ok, err, env);
    });
    m.add(QStringLiteral("envdelete"), [](OpEnv &env, const OpArgs &a) {
        QString err;
        const bool ok = envVarChange(env, false, a.a[0], a.a[1], {}, &err);
        return translate(ok, err, env);
    });
    m.add(QStringLiteral("envpathappend"), [](OpEnv &env, const OpArgs &a) { return pathOp(env, a, QStringLiteral("append")); });
    m.add(QStringLiteral("envpathprepend"), [](OpEnv &env, const OpArgs &a) { return pathOp(env, a, QStringLiteral("prepend")); });
    m.add(QStringLiteral("envpathremove"), [](OpEnv &env, const OpArgs &a) { return pathOp(env, a, QStringLiteral("remove")); });
}

} // namespace updraft::uds

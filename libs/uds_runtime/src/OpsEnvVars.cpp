#include "updraft/core/QtText.h"
#include "QtOpView.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/FsUtil.h"
#include "BuiltinOps.h"

#include <QDir>
#include <QRegularExpression>

// Persistent environment changes on macOS/Linux. Each product and scope owns one generated file:
//   user:   <home>/.config/updraft/profile.d/<id>.sh            (sourced from the user's profile)
//   system: <root>/etc/profile.d/updraft-<id>.sh   (Linux)     /   <root>/etc/paths.d/updraft-<id> (macOS, PATH only)
// The file is regenerated from a small model stored in its second line, so every change is idempotent
// and Updraft never has to parse hand-edited shell.
namespace updraft::uds {

namespace {

QString productId(const QtEnv &env)
{
    QString id = env.prog.product.empty() ? QStringLiteral("default") : QString::fromStdString(env.prog.product);
    id.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    return id;
}

struct Backend {
    QString file;
    bool pathsD = false;
};

bool backendFor(QtEnv &env, const QString &scope, bool forPath, Backend *b, QString *err)
{
    const QString os = QString::fromStdString(env.prog.os());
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

std::string readSmall(const QString &file)
{
    std::string raw, err;
    return Files::readFileLimited(file.toStdString(), 1 << 20, &raw, &err) ? raw : std::string();
}

EnvSnippet loadFor(const Backend &b)
{
    const std::string raw = readSmall(b.file);
    return b.pathsD ? EnvSnippet::fromPathsD(raw) : EnvSnippet::fromShell(raw);
}

// Journaled write of the generated file; removes it when the model became empty.
bool commit(QtEnv &env, const QString &op, const QStringList &args, const Backend &b, const EnvSnippet &m, QString *err)
{
    OpOutcome out;
    bool existed = false;
    if (!env.beginWrite(op, args, b.file, &existed, &out)) {
        *err = QString::fromStdString(out.error);      // an injected crash is signalled through env.crashed, checked by the op
        return false;
    }
    const std::string file = b.file.toStdString();
    std::string why;
    if (m.empty()) {
        if (existed) Files::removeFileOrLink(file);
    } else if (!Files::writeFile(file, b.pathsD ? m.toPathsD() : m.toShell(productId(env).toStdString()), existed ? Files::modeOf(file) : -1, &why)) {
        *err = QtText::fromStd(why);
        return false;
    }
    env.done();
    return true;
}

OpOutcome translate(bool ok, const QString &err, QtEnv &env)
{
    if (ok) return {};
    if (env.crashed) return env.abortOutcome();
    return OpOutcome::fail(err);
}

} // namespace

namespace {
// Strategy implementation for macOS and Linux (managed snippet files, see the file comment).
class PosixSnippetBackend : public EnvBackend {
public:
    bool changePath(OpEnv &raw, const QString &how, const QString &scope, const QString &dirIn, QString *err) override
    {
        QtEnv env(raw);
        Backend b;
        if (!backendFor(env, scope, true, &b, err)) return false;
        const QString dir = QDir::cleanPath(normalizePath(dirIn));
        if (dir.isEmpty() || dir.contains(u'\n')) { *err = QStringLiteral("invalid PATH entry '%1'").arg(dirIn); return false; }
        EnvSnippet m = loadFor(b);
        if (how == u"remove") {
            m.removePath(dir.toStdString());
        } else {
            if (m.hasPath(dir.toStdString())) return true;
            (how == u"prepend" ? m.prepend : m.append).push_back(dir.toStdString());
        }
        if (!commit(env, QStringLiteral("EnvPath") + how, {scope, dir}, b, m, err)) return false;
        if (how != u"remove") env.logInstall(QStringLiteral("envpath"), dir, scope);
        return true;
    }

    bool changeVar(OpEnv &raw, bool set, const QString &scope, const QString &name, const QString &value, QString *err) override
    {
        QtEnv env(raw);
        static const QRegularExpression valid(QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")));
        if (!valid.match(name).hasMatch() || name == u"PATH") {
            *err = QStringLiteral("invalid variable name '%1' (use EnvPath* for PATH)").arg(name);
            return false;
        }
        Backend b;
        if (!backendFor(env, scope, false, &b, err)) return false;
        EnvSnippet m = EnvSnippet::fromShell(readSmall(b.file));
        if (set) m.vars[name.toStdString()] = value.toStdString(); else m.vars.erase(name.toStdString());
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

bool envPathChange(OpEnv &raw, const QString &how, const QString &scope, const QString &dir, QString *err)
{
    QtEnv env(raw);
    const auto backend = makeEnvBackend(env.os);
    if (!backend) { *err = QStringLiteral("no environment backend for '%1'").arg(env.os); return false; }
    return backend->changePath(env, how, scope, dir, err);
}

bool envVarChange(OpEnv &raw, bool set, const QString &scope, const QString &name, const QString &value, QString *err)
{
    QtEnv env(raw);
    const auto backend = makeEnvBackend(env.os);
    if (!backend) { *err = QStringLiteral("no environment backend for '%1'").arg(env.os); return false; }
    return backend->changeVar(env, set, scope, name, value, err);
}

namespace {
OpOutcome pathOp(QtEnv &env, const QtArgs &a, const QString &how)
{
    QString err;
    const bool ok = envPathChange(env, how, a.a[0], a.a[1], &err);
    return translate(ok, err, env);
}
} // namespace

void registerEnvOps(OpRegistry &m)
{
    m.add("envset", qtOp([](QtEnv &env, const QtArgs &a) {
        QString err;
        const bool ok = envVarChange(env, true, a.a[0], a.a[1], a.a[2], &err);
        return translate(ok, err, env);
    }));
    m.add("envdelete", qtOp([](QtEnv &env, const QtArgs &a) {
        QString err;
        const bool ok = envVarChange(env, false, a.a[0], a.a[1], {}, &err);
        return translate(ok, err, env);
    }));
    m.add("envpathappend", qtOp([](QtEnv &env, const QtArgs &a) { return pathOp(env, a, QStringLiteral("append")); }));
    m.add("envpathprepend", qtOp([](QtEnv &env, const QtArgs &a) { return pathOp(env, a, QStringLiteral("prepend")); }));
    m.add("envpathremove", qtOp([](QtEnv &env, const QtArgs &a) { return pathOp(env, a, QStringLiteral("remove")); }));
}

} // namespace updraft::uds

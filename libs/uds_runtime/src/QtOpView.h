#pragma once
// Internal: the Qt face of OpEnv and OpArgs for op files not yet on std strings. Each file drops it as it moves over;
// the header goes away with the last one.
#include "updraft/core/QtJson.h"
#include "updraft/uds/OpApi.h"

#include <QMap>
#include <QStringList>

namespace updraft::uds {

class QtStrs {
public:
    static std::vector<std::string> toStd(const QStringList &l)
    {
        std::vector<std::string> out;
        out.reserve(std::size_t(l.size()));
        for (const QString &s : l) out.push_back(s.toStdString());
        return out;
    }
    static QStringList toQt(const std::vector<std::string> &l)
    {
        QStringList out;
        for (const std::string &s : l) out << QString::fromStdString(s);
        return out;
    }
};

struct QtArgs {
    QStringList a;
    QMap<QString, QStringList> flags;
    QJsonValue data;
    explicit QtArgs(const OpArgs &o) : a(QtStrs::toQt(o.a)), data(o.data.isNull() ? QJsonValue() : QtJson::toQt(o.data))
    {
        for (const auto &[k, v] : o.flags) flags.insert(QString::fromStdString(k), QtStrs::toQt(v));
    }
    bool flag(const QString &n) const { return flags.contains(n); }
    QString flagValue(const QString &n) const { return flags.value(n).value(0); }
};

// Appends Qt strings to a std list (env.warnings << ...).
struct QtAppender {
    std::vector<std::string> &list;
    QtAppender &operator<<(const QString &s)
    {
        list.push_back(s.toStdString());
        return *this;
    }
};

class QtEnv {
public:
    explicit QtEnv(OpEnv &e)
        : env(e), opt(e.opt), prog(e.prog), host(e.host), journal(e.journal), sys(e.sys), installLog(e.installLog), dry(e.dry),
          os(QString::fromStdString(e.os)), opIndex(e.opIndex), crashed(e.crashed), rows(e.rows), warnings{e.warnings}, followUps{e.followUps}
    {
    }
    operator OpEnv &() { return env; }

    OpEnv &env;
    const RunOptions &opt;
    const Program &prog;
    Host &host;
    Journal &journal;
    SystemContext &sys;
    InstallLog &installLog;
    bool &dry;
    const QString os;
    int &opIndex;
    bool &crashed;
    int &rows;
    QtAppender warnings, followUps;

    QString var(const QString &upper) const { return QString::fromStdString(env.var(upper.toStdString())); }
    void setVar(const QString &upper, const QString &value) { env.setVar(upper.toStdString(), value.toStdString()); }
    QString outDir() const { return QString::fromStdString(env.outDir()); }
    QString path(const QString &p) const { return QString::fromStdString(env.path(p.toStdString())); }
    bool record(const QString &op, const QStringList &args, const Undo::List &undo, bool irreversible = false)
    {
        return env.record(op.toStdString(), QtStrs::toStd(args), undo, irreversible);
    }
    void done() { env.done(); }
    OpOutcome abortOutcome() const { return env.abortOutcome(); }
    bool protectFile(const QString &path, Undo::List *undo, QString *err)
    {
        std::string why;
        const bool ok = env.protectFile(path.toStdString(), undo, &why);
        if (!ok && err) *err = QString::fromStdString(why);
        return ok;
    }
    void addDirUndo(const QString &dir, Undo::List *undo, QStringList *created) const
    {
        std::vector<std::string> c = QtStrs::toStd(*created);
        env.addDirUndo(dir.toStdString(), undo, &c);
        *created = QtStrs::toQt(c);
    }
    bool beginWrite(const QString &op, const QStringList &args, const QString &path, bool *existed, OpOutcome *out)
    {
        return env.beginWrite(op.toStdString(), QtStrs::toStd(args), path.toStdString(), existed, out);
    }
    void logInstall(const QString &kind, const QString &target, const QString &meta = {})
    {
        env.logInstall(kind.toStdString(), target.toStdString(), meta.toStdString());
    }
    void note(const QString &s) { host.detail(s); }
    bool isBusy(const QString &p) const { return env.isBusy(p.toStdString()); }
    static QString asideName(const QString &p) { return QString::fromStdString(OpEnv::asideName(p.toStdString())); }
    void deferCleanup(const QString &aside) { env.deferCleanup(aside.toStdString()); }
};

using QtOpImpl = OpOutcome (*)(QtEnv &, const QtArgs &);

// An op written against the Qt view, as an OpImpl.
// Qt view of one install-log entry, for replayers whose bodies are still Qt.
struct QtLogEntry {
    QString kind, target, meta, section;
    explicit QtLogEntry(const InstallLogEntry &e)
        : kind(QString::fromStdString(e.kind)), target(QString::fromStdString(e.target)), meta(QString::fromStdString(e.meta)),
          section(QString::fromStdString(e.section)) {}
};

using QtReplayFn = void (*)(OpEnv &, const InstallLogEntry &, QStringList &, bool &);
inline LogReplayFn qtReplayer(QtReplayFn f)
{
    return [f](OpEnv &env, const InstallLogEntry &e, std::vector<std::string> &warnings, bool &crash) {
        QStringList w;
        f(env, e, w, crash);
        for (const QString &s : w) warnings.push_back(s.toStdString());
    };
}

inline bool removePathJournaledQt(OpEnv &env, const QString &op, const QString &path, QString *err, OpOutcome *crash)
{
    std::string why;
    const bool ok = removePathJournaled(env, op.toStdString(), path.toStdString(), &why, crash);
    if (!ok && err) *err = QString::fromStdString(why);
    return ok;
}

inline OpImpl qtOp(QtOpImpl f)
{
    return [f](OpEnv &env, const OpArgs &a) {
        QtEnv q(env);
        return f(q, QtArgs(a));
    };
}

} // namespace updraft::uds

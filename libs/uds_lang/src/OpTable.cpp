#include "updraft/uds/OpTable.h"

namespace updraft::uds::optable {

namespace {
QList<OpSpec> build()
{
    QList<OpSpec> t;
    auto add = [&](OpSpec s) { t.append(std::move(s)); };
    const QStringList posix{"macos", "linux"};

    add({"StrCpy", 2, 2, {}, {0}, {}, {}, false});
    add({"StrCmp", 2, 4, {}, {}, {2, 3}, {}, false});
    add({"IntOp", 4, 4, {}, {0}, {}, {}, false});
    add({"Sleep", 1, 1, {}, {}, {}, {}, true});
    add({"DetailPrint", 1, 1, {}, {}, {}, {}, false});
    add({"MessageBox", 2, 6, {{"sd", 1}}, {}, {3, 5}, {}, false, true});

    add({"SetOutPath", 1, 1, {}, {}, {}, {}, true});
    add({"File", 1, -1, {{"r", 0}, {"x", 1}, {"oname", 0}}, {}, {}, {}, true});
    add({"Delete", 1, 1, {}, {}, {}, {}, true});
    add({"RMDir", 1, 1, {{"r", 0}}, {}, {}, {}, true});
    add({"Rename", 2, 2, {}, {}, {}, {}, true});
    add({"CopyFiles", 2, 2, {{"r", 0}}, {}, {}, {}, true});
    add({"CreateDirectory", 1, 1, {}, {}, {}, {}, true});
    add({"Chmod", 2, 2, {}, {}, {}, posix, true});
    add({"Symlink", 2, 2, {}, {}, {}, posix, true});
    add({"IfFileExists", 1, 3, {}, {}, {1, 2}, {}, false});

    add({"FileWrite", 2, 2, {{"append", 0}}, {}, {}, {}, true});
    add({"FileReplace", 3, 3, {}, {}, {}, {}, true});
    add({"WriteINIStr", 4, 4, {}, {}, {}, {}, true});
    add({"ReadINIStr", 4, 4, {}, {0}, {}, {}, false});
    add({"DeleteINIStr", 3, 3, {}, {}, {}, {}, true});
    add({"JsonSet", 3, 3, {}, {}, {}, {}, true});
    add({"JsonGet", 3, 3, {}, {0}, {}, {}, false});

    add({"Exec", 1, 1, {}, {}, {}, {}, true});
    add({"ExecWait", 1, 2, {{"timeout", 1}}, {1}, {}, {}, true});
    add({"ExecCapture", 2, 3, {{"timeout", 1}}, {1, 2}, {}, {}, true});
    add({"ReadEnvStr", 2, 2, {}, {0}, {}, {}, false});
    add({"EnvSet", 3, 3, {}, {}, {}, {}, true});
    add({"EnvDelete", 2, 2, {}, {}, {}, {}, true});
    add({"EnvPathAppend", 2, 2, {}, {}, {}, {}, true});
    add({"EnvPathPrepend", 2, 2, {}, {}, {}, {}, true});
    add({"EnvPathRemove", 2, 2, {}, {}, {}, {}, true});

    // ---- M3: platform integration ----
    const QStringList win{"windows"};
    for (const char *n : {"WriteRegStr", "WriteRegExpandStr", "WriteRegDWORD", "WriteRegQWORD"}) add({n, 4, 4, {}, {}, {}, win, true});
    add({"ReadRegStr", 4, 4, {}, {0}, {}, win, false});
    add({"DeleteRegValue", 3, 3, {}, {}, {}, win, true});
    add({"DeleteRegKey", 2, 2, {}, {}, {}, win, true});
    add({"CreateShortcut", 2, 3, {{"icon", 1}, {"desc", 1}, {"workdir", 1}}, {}, {}, {}, true});
    add({"RegisterFileAssoc", 2, 2, {{"desc", 1}, {"machine", 0}, {"icon", 1}, {"progid", 1}, {"mime", 1}, {"bundleid", 1}, {"default", 0}, {"policy", 0}}, {}, {}, {}, true});
    add({"AddUninstallEntry", 5, 5, {{"icon", 1}, {"machine", 0}, {"modify", 1}}, {}, {}, {}, true});
    add({"ServiceInstall", 2, 2, {{"start", 1}, {"user", 0}, {"desc", 1}}, {}, {}, {}, true});
    add({"ServiceRemove", 1, 1, {{"user", 0}}, {}, {}, {}, true});
    add({"ServiceStart", 1, 1, {{"user", 0}}, {}, {}, {}, true});
    add({"ServiceStop", 1, 1, {{"user", 0}}, {}, {}, {}, true});
    add({"FirewallAllow", 1, 2, {{"port", 1}, {"proto", 1}}, {}, {}, {}, true});
    add({"FirewallRemove", 1, 1, {}, {}, {}, {}, true});
    add({"ScheduledTask", 2, 2, {{"trigger", 1}, {"at", 1}, {"args", 1}, {"user", 0}}, {}, {}, {}, true});
    add({"ScheduledTaskRemove", 1, 1, {{"user", 0}}, {}, {}, {}, true});
    add({"RebootRequired", 0, 0, {}, {}, {}, {}, false});
    add({"CheckDiskSpace", 2, 2, {}, {0}, {}, {}, false});
    add({"OSVersion", 1, 1, {}, {0}, {}, {}, false});
    add({"IsUserAdmin", 1, 1, {}, {0}, {}, {}, false});
    return t;
}
} // namespace

QList<OpSpec> all()
{
    static const QList<OpSpec> t = build();
    return t;
}

const OpSpec *find(const QString &name)
{
    static const QMap<QString, OpSpec> m = [] {
        QMap<QString, OpSpec> r;
        for (const OpSpec &s : all()) r.insert(s.name.toLower(), s);
        return r;
    }();
    const auto it = m.constFind(name.toLower());
    return it == m.cend() ? nullptr : &*it;
}

namespace {
const QSet<QString> &controls()
{
    static const QSet<QString> s = {"goto", "call", "return", "abort", "quit", "var", "section", "sectionend",
                                    "function", "functionend", "page", "name", "version", "product", "installdir",
                                    "requestexecutionlevel", "wizardicon", "wizardimage", "wizardcolor", "activation", "requires", "macbundleid"};
    return s;
}
} // namespace

bool isControl(const QString &n) { return controls().contains(n); }

QStringList controlKeywords()
{
    QStringList l(controls().cbegin(), controls().cend());
    l.sort();
    return l;
}

} // namespace updraft::uds::optable

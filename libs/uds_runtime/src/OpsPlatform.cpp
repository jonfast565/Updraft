// Shortcuts (CreateShortcut) and Add/Remove Programs entries (AddUninstallEntry). Each op picks its behaviour from
// the *script's* target OS (env.os); Windows-targeted scripts run against the SystemContext's registry store in
// sandboxes and against the real system only in UPDRAFT_WINDOWS_SUPPORT builds.
#include "BuiltinOps.h"
#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/SystemProbe.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Undo.h"

#include <algorithm>

namespace updraft::uds
{

using base::Json;
using base::Text;

namespace
{

// ---------- shortcuts ----------

struct Shortcut
{
    std::string path, target, args, icon, desc, workDir;
    std::vector<std::string> argv; // target, then the split arguments

    static Shortcut of(const OpEnv& env, const OpArgs& a)
    {
        Shortcut s
        {
            env.path(a.a[0]),
            env.path(a.a[1]),
            a.arg(2),
            a.flagValue("icon"),
            a.flagValue("desc"),
            a.flagValue("workdir"),
            {}
        };

        s.argv.push_back(s.target);

        if (!Text::trimmedUnicode(s.args).empty())
        {
            for (const std::string& w : base::Process::splitCommand(s.args))
            {
                s.argv.push_back(w);
            }
        }

        return s;
    }

    bool hasControlChars() const
    {
        for (const std::string* v : { &path, &target, &args, &icon, &desc, &workDir })
        {
            if (SystemRules::hasControlChars(*v))
            {
                return true;
            }
        }

        return false;
    }
};

// The file name before its last '.' (QFileInfo::completeBaseName).
std::string completeBaseName(const std::string& path)
{
    const std::string name = Files::fileName(path);
    const std::size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

OpOutcome linuxShortcut(OpEnv& env, Shortcut s)
{
    if (!s.path.ends_with(".desktop"))
    {
        s.path += ".desktop";
    }

    std::vector<std::string> exec;

    for (const std::string& w : s.argv)
    {
        exec.push_back(SystemRules::desktopExecArg(w));
    }

    std::string text = "[Desktop Entry]\nType=Application\nName=" + completeBaseName(s.path) +
                       "\nExec=" + Text::join(exec, " ") + "\nTerminal=false\n";

    if (!s.icon.empty())
    {
        text += "Icon=" + env.path(s.icon) + "\n";
    }

    if (!s.desc.empty())
    {
        text += "Comment=" + s.desc + "\n";
    }

    if (!s.workDir.empty())
    {
        text += "Path=" + env.path(s.workDir) + "\n";
    }

    return JournaledFile::write(env, "CreateShortcut", s.path, text, 0755);
}

// An app bundle, or a program on Haiku: a symbolic link, which Finder, Launchpad and the Dock treat like the app itself.
OpOutcome linkTo(OpEnv& env, const Shortcut& s)
{
    if (s.path == s.target)
    {
        return {}; // installed right there already
    }

    if (Files::existsAny(s.path))
    {
        if (Files::isLink(s.path) && Files::readLink(s.path) == s.target)
        {
            env.logInstall("symlink", s.path);
            return {};
        }

        return OpOutcome::fail(s.path + " already exists");
    }

    Undo::List undo;
    std::vector<std::string> created;
    env.addDirUndo(Files::folderOf(base::Fs::absolutePath(s.path)), &undo, &created);
    undo.push_back(Undo::removeFile(s.path));

    if (!env.record("CreateShortcut", { s.path, s.target }, undo))
    {
        return env.abortOutcome();
    }

    std::string err;
    if (!Files::ensureParent(s.path, &err) || !Files::makeSymlink(s.target, s.path, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();

    for (const std::string& d : created)
    {
        env.logInstall("dir", d);
    }

    env.logInstall("symlink", s.path);
    return {};
}

OpOutcome macShortcut(OpEnv& env, Shortcut s)
{
    const std::string tail = s.target.size() >= 4 ? s.target.substr(s.target.size() - 4) : std::string();
    if (Text::equalsIgnoreCase(tail, ".app") && Text::trimmedUnicode(s.args).empty())
    {
        return linkTo(env, s);
    }

    if (!s.path.ends_with(".command"))
    {
        s.path += ".command";
    }

    std::vector<std::string> words;

    for (const std::string& w : s.argv)
    {
        words.push_back(SystemRules::shellArg(w));
    }

    return JournaledFile::write(env, "CreateShortcut", s.path,
                                "#!/bin/sh\nexec " + Text::join(words, " ") + " \"$@\"\n", 0755);
}

// Deskbar's menu is a folder of links. One can't carry arguments: then it is a small script.
OpOutcome haikuShortcut(OpEnv& env, const Shortcut& s)
{
    if (Text::trimmedUnicode(s.args).empty())
    {
        return linkTo(env, s);
    }

    std::vector<std::string> words;

    for (const std::string& w : s.argv)
    {
        words.push_back(SystemRules::shellArg(w));
    }

    return JournaledFile::write(env, "CreateShortcut", s.path,
                                "#!/bin/sh\nexec " + Text::join(words, " ") + " \"$@\"\n", 0755);
}

OpOutcome windowsShortcut(OpEnv& env, Shortcut s)
{
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    if (!s.path.ends_with(".lnk"))
    {
        s.path += ".lnk";
    }

    s.args = Strings::windowsCommand(s.args);

    if (Reg::sandboxed(env))
    { // sandbox stand-in: a readable text record at the .lnk path
        const std::string text = "[updraft-shortcut]\ntarget=" + s.target + "\nargs=" + s.args + "\nicon=" + s.icon +
                                 "\ndescription=" + s.desc + "\n";
        return JournaledFile::write(env, "CreateShortcut", s.path, text, -1);
    }

    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite("CreateShortcut", { s.path }, s.path, &existed, &out))
    {
        return out;
    }

    std::string err;

    if (!Files::ensureParent(s.path, &err))
    {
        return OpOutcome::fail(err); // e.g. a Start Menu folder of its own
    }

    const std::string icon = s.icon.empty() ? std::string() : env.path(s.icon),
                      workDir = s.workDir.empty() ? std::string() : env.path(s.workDir);
    if (!WindowsShell::writeShortcut(s.path, s.target, s.args, icon, s.desc, workDir, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    env.logInstall("file", s.path);
    return {};
}

OpOutcome opCreateShortcut(OpEnv& env, const OpArgs& a)
{
    const Shortcut s = Shortcut::of(env, a);

    if (s.hasControlChars())
    {
        return OpOutcome::fail("CreateShortcut: a value contains a control character");
    }

    if (env.os == "linux")
    {
        return linuxShortcut(env, s);
    }

    if (env.os == "macos")
    {
        return macShortcut(env, s);
    }

    if (env.os == "haiku")
    {
        return haikuShortcut(env, s);
    }

    return windowsShortcut(env, s);
}

// ---------- Add/Remove Programs ----------

// [A-Za-z0-9._-]{1,64}
bool validEntryId(const std::string& id)
{
    return !id.empty() && id.size() <= 64 &&
           std::all_of(id.begin(), id.end(),
                       [](char c)
                       {
                           return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                                  c == '.' || c == '_' || c == '-';
                       });
}

OpOutcome windowsUninstallEntry(OpEnv& env, const OpArgs& a)
{
    const std::string key = std::string(a.flag("machine") ? "HKLM" : "HKCU") +
                            "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + a.a[0];
    const std::string op = "AddUninstallEntry";
    OpOutcome out;

    const std::pair<const char*, std::string> strs[] =
    {
        {
            "DisplayName",
            a.a[1]
        },
        {
            "DisplayVersion",
            a.a[2]
        },
        {
            "Publisher",
            a.a[3]
        },
        {
            "UninstallString",
            Reg::nativeInstDir(env, Strings::windowsCommand(a.a[4]))
        },
        {
            "InstallLocation",
            Reg::nativeInstDir(env, env.outDir())
        }
    };

    for (const auto& [n, v] : strs)
    {
        if (!Reg::put(env, op, key, n, { "sz", v }, &out))
        {
            return out;
        }
    }

    if (!a.flagValue("icon").empty() &&
        !Reg::put(env, op, key, "DisplayIcon", { "sz", env.path(a.flagValue("icon")) }, &out))
    {
        return out;
    }

    // /modify: Settings and Programs and Features show a Modify (Change) button that runs this command
    // (for example "<setup>" --modify "$INSTDIR"); Windows has no Repair button for programs that are not MSI.
    const std::string modify = Reg::nativeInstDir(env, Strings::windowsCommand(a.flagValue("modify")));

    if (!modify.empty() && !Reg::put(env, op, key, "ModifyPath", { "sz", modify }, &out))
    {
        return out;
    }

    if (modify.empty() && !Reg::put(env, op, key, "NoModify", { "dword", "1" }, &out))
    {
        return out;
    }

    if (!Reg::put(env, op, key, "NoRepair", { "dword", "1" }, &out))
    {
        return out;
    }

    return {};
}

OpOutcome opAddUninstallEntry(OpEnv& env, const OpArgs& a)
{
    const std::string& id = a.a[0];

    if (!validEntryId(id))
    {
        return OpOutcome::fail("invalid uninstall entry id '" + id + "'");
    }

    if (env.os == "windows")
    {
        return windowsUninstallEntry(env, a);
    }

    const std::string dir = env.sys.home + (env.os == "macos"   ? "/Library/Application Support/Updraft/installed"
                                            : env.os == "haiku" ? "/config/settings/updraft/installed"
                                                                : "/.local/share/updraft/installed");
    Json rec = Json::Object{};
    rec.set("id", id)
        .set("name", a.a[1])
        .set("version", a.a[2])
        .set("publisher", a.a[3])
        .set("uninstall", a.a[4])
        .set("location", env.outDir());

    if (!a.flagValue("modify").empty())
    {
        rec.set("modify", a.flagValue("modify"));
    }

    return JournaledFile::write(env, "AddUninstallEntry", dir + "/" + id + ".json", rec.dump(4) + "\n", 0644);
}

} // namespace

void registerPlatformOps(OpRegistry& m)
{
    m.add("createshortcut", opCreateShortcut);
    m.add("adduninstallentry", opAddUninstallEntry);
}

} // namespace updraft::uds

// RegisterFileAssoc and the uninstall of the defaults it set. Windows: ProgId, OpenWithProgids, Default Apps
// capabilities and optionally the default-associations policy (registry store in sandboxes, the real registry in
// UPDRAFT_WINDOWS_SUPPORT builds). Linux: a desktop entry, a shared-mime-info package and mimeapps.list. macOS:
// LaunchServices.
#include "AssocNames.h"
#include "BuiltinOps.h"
#include "JournaledFile.h"
#include "LaunchServices.h"
#include "MimeApps.h"
#include "Reg.h"
#include "SystemCommand.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Strings.h"
#include "Utf16Less.h"
#include "WindowsShell.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace updraft::uds
{

using base::Json;
using base::Text;

namespace
{

std::string asciiUpper(std::string s)
{
    for (char& c : s)
    {
        if (c >= 'a' && c <= 'z')
        {
            c = char(c - 'a' + 'A');
        }
    }

    return s;
}

bool endsWithIgnoreCase(const std::string& s, const std::string& suffix)
{
    return s.size() >= suffix.size() && AssocNames::asciiLower(s.substr(s.size() - suffix.size())) == suffix;
}

std::string winPath(std::string p)
{
    std::replace(p.begin(), p.end(), '/', '\\');
    return p;
}

Json parseObject(const std::string& text)
{
    const auto doc = Json::parse(text);

    return doc && doc->isObject() ? *doc : Json(Json::Object{});
}

// Windows "IT policy" default associations: an XML file named by
// HKLM\SOFTWARE\Policies\Microsoft\Windows\System\DefaultAssociationsConfiguration, applied at each user's next
// sign-in. Empty with *error when the existing file does not parse (the other entries in it would be lost) or a value
// cannot be carried in XML.
std::string mergeDefaultAssociations(const std::string& file, const std::string& ext, const std::string& progId,
                                     const std::string& app, std::string* error)
{
    std::map<std::string, std::pair<std::string, std::string>, Utf16Less> entries; // .ext -> (ProgId, ApplicationName)
    std::string why;

    const auto text = base::Fs::readFile(file, 16 << 20, &why);

    if (!text && base::Fs::existsAny(file))
    {
        *error = file + " can't be read (" + why + "); it is not replaced";

        return {};
    }

    base::XmlElement old;

    if (text && !base::Xml::read(*text, &old, &why))
    {
        *error = file + " is not valid XML (" + why + "); it is not replaced";

        return {};
    }

    const auto textOf = [](const base::XmlElement& element, const char* name)
    {
        const std::string* attribute = element.attribute(name);

        return attribute ? Text::readUtf8(*attribute) : std::string();
    };

    for (const base::XmlElement& element : old.children)
    {
        if (element.name == "Association")
        {
            entries[Text::lowerUnicode(textOf(element, "Identifier"))] =
            {
                textOf(element, "ProgId"), textOf(element, "ApplicationName")
            };
        }
    }

    entries[Text::lowerUnicode(ext)] = { progId, app };

    base::XmlElement root
    {
        "DefaultAssociations",
        {},
        {},
        {}
    };

    for (const auto& [id, names] : entries)
    {
        root.add("Association").set("Identifier", id).set("ProgId", names.first).set("ApplicationName", names.second);
    }

    const std::string xml = base::Xml::write(root, &why);

    if (xml.empty())
    {
        *error = why;
    }

    return xml;
}

// The extension's own default: only taken when no other program has it (a user's or another program's choice stays).
OpOutcome claimExtension(OpEnv& env, const std::string& classes, const std::string& ext, const std::string& progId)
{
    Reg reg;

    std::string err;
    if (!reg.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    RegValue cur;
    const bool had = reg.get(classes + "\\" + ext, {}, &cur) && !cur.data.empty();
    const std::string current = Text::readUtf8(cur.data);
    if (had && !Text::equalsIgnoreCase(current, progId))
    {
        env.note(ext + " files already open with " + current + "; " + AssocNames::registeredAppName(env) +
                 " is offered under \"Open with\"");
        return {};
    }

    OpOutcome out;

    return Reg::put(env, "RegisterFileAssoc", classes + "\\" + ext, {}, { "sz", progId }, &out, true) ? OpOutcome{}
                                                                                                      : out;
}

OpOutcome writePolicy(OpEnv& env, const std::string& ext, const std::string& progId)
{
    const std::string op = "RegisterFileAssoc";
    const std::string app = AssocNames::registeredAppName(env);
    const std::string file = env.sys.programData + "/" + AssocNames::appBase(env) + "/DefaultAssociations.xml";
    const std::string polKey = "HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System";
    const std::string polName = "DefaultAssociationsConfiguration";
    Reg reg;
    std::string err;

    if (!reg.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    RegValue cur;
    if (reg.get(polKey, polName, &cur) && !cur.data.empty() &&
        !Text::equalsIgnoreCase(Text::readUtf8(cur.data), winPath(file)))
    {
        return OpOutcome::fail("a default-associations policy is already configured (" + Text::readUtf8(cur.data) +
                               "); it is not replaced");
    }

    const std::string merged = mergeDefaultAssociations(file, ext, progId, app, &err);

    if (merged.empty())
    {
        return OpOutcome::fail(err);
    }

    OpOutcome outcome = JournaledFile::write(env, op, file, merged, 0644);
    if (!outcome.ok || outcome.crash)
    {
        return outcome;
    }

    OpOutcome out;
    if (!Reg::put(env, op, polKey, polName, { "sz", winPath(file) }, &out))
    {
        return out;
    }

    env.note(app + " will open " + ext +
             " files for every user from their next sign-in (Windows default-associations policy)");
    return {};
}

// Makes the program the default for the extension where the script asks for it, as far as Windows allows.
OpOutcome windowsDefault(OpEnv& env, const OpArgs& a, const std::string& ext, const std::string& progId,
                         const std::string& app)
{
    if (a.flag("policy"))
    {
        return writePolicy(env, ext, progId);
    }

    if (a.flag("default"))
    {
        // Windows 10/11 only let the user choose the default app: hand them the Settings page for this program
        const std::string param = a.flag("machine") ? "registeredAppMachine" : "registeredAppUser";

        env.followUps.push_back("default-apps ms-settings:defaultapps?" + param + "=" + base::Url::percentEncode(app));
    }

    return {};
}

OpOutcome windowsFileAssoc(OpEnv& env, const OpArgs& a, const std::string& ext, const std::string& command,
                           const std::string& desc, const std::string& progId)
{
    const bool policy = a.flag("policy");

    if (policy && env.prog.execLevel != "admin")
    {
        return OpOutcome::fail(
            "RegisterFileAssoc /policy needs `RequestExecutionLevel admin` (it writes a machine-wide policy)");
    }

    const bool machine = a.flag("machine") || policy;
    const std::string hive = machine ? "HKLM" : "HKCU";
    const std::string classes = hive + "\\Software\\Classes";
    const std::string op = "RegisterFileAssoc";
    std::string icon = a.flagValue("icon");
    const std::vector<std::string> words = base::Process::splitCommand(command);
    icon = icon.empty() ? winPath(words.empty() ? std::string() : words.front()) + ",0" : winPath(env.path(icon));

    if (SystemRules::hasControlChars(icon))
    {
        return OpOutcome::fail("RegisterFileAssoc: a value contains a control character");
    }

    OpOutcome out;

    const auto put = [&](const std::string& key, const std::string& name, const std::string& data)
    {
        return Reg::put(env, op, key, name, { "sz", data }, &out);
    };

    // the ProgId: what opening a file runs, its icon, its description
    const std::string progKey = classes + "\\" + progId;
    if (!put(progKey, {}, desc) || !put(progKey + "\\DefaultIcon", {}, icon) ||
        !put(progKey + "\\shell\\open\\command", {}, Strings::windowsCommand(command)))
    {
        return out;
    }

    if (OpOutcome outcome = claimExtension(env, classes, ext, progId); !outcome.ok || outcome.crash)
    {
        return outcome;
    }

    // listed under "Open with" (after the extension's own value: undo and uninstall run backwards, so the key that
    // value may have created is emptied last and removed with it)
    if (!put(classes + "\\" + ext + "\\OpenWithProgids", progId, {}))
    {
        return out;
    }

    // Default Apps: Capabilities + RegisteredApplications
    const std::string app = AssocNames::registeredAppName(env);

    const std::string capsRel = "Software\\" + AssocNames::appBase(env) + "\\Capabilities";
    const std::string caps = hive + "\\" + capsRel;
    if (!put(caps, "ApplicationName", app) || !put(caps, "ApplicationDescription", desc) ||
        !put(caps + "\\FileAssociations", ext, progId) ||
        !put(hive + "\\Software\\RegisteredApplications", app, capsRel))
    {
        return out;
    }

    if (OpOutcome outcome = windowsDefault(env, a, ext, progId, app); !outcome.ok || outcome.crash)
    {
        return outcome;
    }

    if (!Reg::sandboxed(env))
    {
        WindowsShell::notifyAssociationsChanged();
    }

    return {};
}

std::string desktopEntry(const OpEnv& env, const OpArgs& a, const std::string& command, const std::string& desc,
                         const std::string& mime)
{
    std::vector<std::string> exec;

    for (const std::string& w : base::Process::splitCommand(command))
    {
        exec.push_back(SystemRules::desktopExecArg(w));
    }

    std::string text = "[Desktop Entry]\nType=Application\nName=" + desc + "\nExec=" + Text::join(exec, " ") +
                       " %f\nMimeType=" + mime + ";\nNoDisplay=true\n";

    if (!a.flagValue("icon").empty())
    {
        text += "Icon=" + env.path(a.flagValue("icon")) + "\n";
    }

    return text;
}

std::string mimePackage(const std::string& ext, const std::string& mime, const std::string& desc, std::string* why)
{
    base::XmlElement info
    {
        "mime-info",
        {
            { "xmlns", "http://www.freedesktop.org/standards/shared-mime-info" }
        },
        {},
        {}
    };

    base::XmlElement& type = info.add("mime-type").set("type", mime);

    type.add("comment", desc);
    type.add("glob").set("pattern", "*" + ext);
    return base::Xml::write(info, why);
}

OpOutcome linuxFileAssoc(OpEnv& env, const OpArgs& a, const std::string& ext, const std::string& command,
                         const std::string& desc, const std::string& progId)
{
    const std::string desktopId = progId + ".desktop";
    const std::string apps = env.sys.home + "/.local/share/applications/" + desktopId;
    const std::string mimeXml = env.sys.home + "/.local/share/mime/packages/" + progId + ".xml";
    const std::string mime =
        a.flagValue("mime").empty() ? "application/x-" + AssocNames::asciiLower(ext.substr(1)) : a.flagValue("mime");

    if (!AssocNames::validMime(mime))
    {
        return OpOutcome::fail("invalid MIME type '" + mime + "'");
    }

    std::string why;
    const std::string xml = mimePackage(ext, mime, desc, &why);

    if (xml.empty())
    {
        return OpOutcome::fail("RegisterFileAssoc: " + why);
    }

    OpOutcome outcome =
        JournaledFile::write(env, "RegisterFileAssoc", apps, desktopEntry(env, a, command, desc, mime), 0644);

    if (!outcome.ok || outcome.crash)
    {
        return outcome;
    }

    outcome = JournaledFile::write(env, "RegisterFileAssoc", mimeXml, xml, 0644);

    if (!outcome.ok || outcome.crash)
    {
        return outcome;
    }

    if (a.flag("default"))
    {
        // the user's own choice list (XDG): this user only, which is also where the desktop file lives
        const std::string list = env.sys.home + "/.config/mimeapps.list";
        std::string previous;

        OpOutcome out;
        if (!MimeApps::setDefault(env, "RegisterFileAssoc", list, mime, desktopId + ";", {}, &previous, &out))
        {
            return out;
        }

        Json meta = Json::Object{};

        meta.set("mime", mime).set("ours", desktopId + ";").set("previous", previous);
        env.logInstall("mime_default", list, meta.dump());
    }

    if (!Reg::sandboxed(env))
    {
        // best effort: refresh the databases so the association takes effect now
        std::string ignore;

        SystemCommand::run("update-mime-database", { env.sys.home + "/.local/share/mime" }, &ignore);
        SystemCommand::run("update-desktop-database", { Files::folderOf(base::Fs::absolutePath(apps)) }, &ignore);
    }

    return {};
}

OpOutcome macFileAssoc(OpEnv& env, const OpArgs& a, const std::string& ext, const std::string& command)
{
    const std::string bundleId = a.flagValue("bundleid");

    if (!AssocNames::validBundleId(bundleId))
    {
        return OpOutcome::fail("RegisterFileAssoc on macOS needs /bundleid with the app's CFBundleIdentifier (got '" +
                               bundleId + "')");
    }

    const std::string app = env.path(command);

    if (!endsWithIgnoreCase(app, ".app"))
    {
        return OpOutcome::fail("RegisterFileAssoc on macOS takes the installed .app bundle, not '" + command + "'");
    }

    const std::string root = Reg::sandboxed(env) ? env.sys.sysRoot : std::string();

    if (root.empty() && !Files::isDir(app))
    {
        return OpOutcome::fail(app + " is not installed");
    }

    // The app's Info.plist declares the document types it opens (CFBundleDocumentTypes); registering makes
    // LaunchServices read it now rather than whenever Finder notices the app.
    // Read the current handler first: for a type nobody has chosen a default for, registering an app that claims it
    // makes that app the handler at once, and the earlier one would never be restored on uninstall.
    const std::string previous = a.flag("default") ? LaunchServices::defaultHandler(root, ext) : std::string();
    std::string err;

    if (!LaunchServices::registerApp(root, app, &err))
    {
        return OpOutcome::fail(err);
    }

    if (!a.flag("default") || previous == bundleId)
    {
        return {};
    }

    if (!env.record("RegisterFileAssoc", { ext, bundleId }, { LaunchServices::undoDefault(root, ext, previous) }))
    {
        return env.abortOutcome();
    }

    bool pending = false;

    if (!LaunchServices::setDefaultHandler(root, ext, bundleId, &err, &pending))
    {
        return OpOutcome::fail(err);
    }

    env.done();

    if (pending)
    {
        env.note("macOS asked to confirm opening " + ext + " files with " + bundleId +
                 "; it changes once the user confirms");
    }

    Json meta = Json::Object{};

    meta.set("bundle", bundleId).set("previous", previous).set("root", root);
    env.logInstall("ls_default", ext, meta.dump());
    return {};
}

// RegisterFileAssoc ext command [/desc d] [/icon file] [/progid id] [/mime type] [/bundleid id] [/machine] [/default]
// [/policy]
OpOutcome opRegisterFileAssoc(OpEnv& env, const OpArgs& a)
{
    const std::string ext = a.a[0].starts_with('.') ? a.a[0] : "." + a.a[0];

    if (!AssocNames::validExt(ext) || AssocNames::alnum(ext).empty())
    {
        return OpOutcome::fail("invalid extension '" + a.a[0] + "'");
    }

    const std::string& command = a.a[1];
    const std::string desc = a.flagValue("desc").empty() ? asciiUpper(ext.substr(1)) + " file" : a.flagValue("desc");

    for (const std::string& v :
         { command, desc, a.flagValue("icon"), a.flagValue("progid"), a.flagValue("mime"), a.flagValue("bundleid") })
    {
        if (SystemRules::hasControlChars(v))
        {
            return OpOutcome::fail("RegisterFileAssoc: a value contains a control character");
        }
    }

    std::string progId = a.flagValue("progid");

    if (progId.empty())
    {
        progId = AssocNames::defaultProgId(env, ext);
    }
    else if (!AssocNames::validProgId(progId))
    {
        return OpOutcome::fail("invalid ProgId '" + progId +
                               "' (letters, digits and dots, starting with a letter, at most 39)");
    }

    if (a.flag("policy") && env.os != "windows")
    {
        return OpOutcome::fail("/policy is Windows-only");
    }

    if (env.os == "windows")
    {
        if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
        {
            return OpOutcome::fail(why);
        }

        return windowsFileAssoc(env, a, ext, command, desc, progId);
    }

    if (env.os == "linux")
    {
        return linuxFileAssoc(env, a, ext, command, desc, progId);
    }

    if (env.os == "macos")
    {
        return macFileAssoc(env, a, ext, command);
    }

    return OpOutcome::fail("file associations are not supported on " + env.os);
}

using Warnings = std::vector<std::string>;

// mimeapps.list: put back the previous default app, unless the user has chosen another one since.
void replayMimeDefault(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    const Json object = parseObject(e.meta);
    OpOutcome out;

    if (MimeApps::setDefault(env, "Uninstall", e.target, object["mime"].asString(), object["previous"].asString(),
                             object["ours"].asString(), nullptr, &out))
    {
        return;
    }

    if (out.crash)
    {
        crash = true;
    }
    else
    {
        warnings.push_back("could not restore the default app for " + object["mime"].asString() + ": " + out.error);
    }
}

// LaunchServices: put back the previous default app, unless another one was chosen since.
void replayLsDefault(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    const Json object = parseObject(e.meta);
    const std::string root = object["root"].asString();
    const std::string ours = object["bundle"].asString();
    const std::string prev = object["previous"].asString();

    if (prev.empty() || LaunchServices::defaultHandler(root, e.target) != ours)
    {
        return;
    }

    if (!env.record("Uninstall", { e.target, prev }, { LaunchServices::undoDefault(root, e.target, ours) }))
    {
        crash = env.crashed;
        return;
    }

    std::string err;
    bool pending = false;

    if (!LaunchServices::setDefaultHandler(root, e.target, prev, &err, &pending))
    {
        warnings.push_back(err);
        return;
    }

    env.done();

    if (pending)
    {
        warnings.push_back("macOS asked to confirm giving " + e.target + " files back to " + prev +
                           "; it changes once the user confirms");
    }
}

}

void registerFileAssocOps(OpRegistry& m)
{
    m.add("registerfileassoc", opRegisterFileAssoc);
    registerLogReplayer("mime_default", replayMimeDefault);
    registerLogReplayer("ls_default", replayLsDefault);
}

} // namespace updraft::uds

// RegisterFileAssoc and the uninstall of the defaults it set. Windows: ProgId, OpenWithProgids, Default Apps
// capabilities and optionally the default-associations policy (registry store in sandboxes, the real registry in
// UPDRAFT_WINDOWS_SUPPORT builds). Linux: a desktop entry, a shared-mime-info package and mimeapps.list. macOS:
// LaunchServices.
#include "BuiltinOps.h"
#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/base/Xml.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace updraft::uds
{

using base::Json;
using base::Text;

namespace
{

bool asciiAlpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool asciiAlnum(char c)
{
    return asciiAlpha(c) || (c >= '0' && c <= '9');
}

bool allOf(const std::string& s, const char* extra)
{
    return std::all_of(s.begin(), s.end(),
                       [&](char c)
                       {
                           return asciiAlnum(c) || std::strchr(extra, c) != nullptr;
                       });
}

std::string asciiLower(std::string s)
{
    for (char& c : s)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = char(c - 'A' + 'a');
        }
    }

    return s;
}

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
    return s.size() >= suffix.size() && asciiLower(s.substr(s.size() - suffix.size())) == suffix;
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

// The names an association is filed under.
class AssocNames
{
public:
    // Letters and digits only (ProgIds, registry key names, desktop file ids).
    static std::string alnum(const std::string& s)
    {
        std::string out;

        for (const char c : s)
        {
            if (asciiAlnum(c))
            {
                out += c;
            }
        }

        return out;
    }

    // The product's name as used in ProgIds and registry paths: ASCII letters/digits, starting with a letter.
    static std::string appBase(const OpEnv& env)
    {
        std::string b = alnum(env.prog.product.empty() ? env.prog.name : env.prog.product);

        if (b.empty() || !asciiAlpha(b[0]))
        {
            b = "App" + b;
        }

        return b;
    }

    // "<Product>.<ext>": no spaces, starts with a letter, at most 39 characters (the Windows ProgId rules).
    static std::string defaultProgId(const OpEnv& env, const std::string& ext)
    {
        const std::string e = asciiLower(alnum(ext));
        return appBase(env).substr(0, 39 - 1 - e.size()) + "." + e;
    }

    // The name Windows lists the program under in Default Apps. It is both the RegisteredApplications value name and
    // the registeredAppUser / registeredAppMachine argument of the ms-settings link, so both come from here.
    static std::string registeredAppName(const OpEnv& env)
    {
        std::string n = env.prog.name.empty() ? env.prog.product : env.prog.name;
        std::erase(n, '\\');
        n = Text::trimmedUnicode(n);
        return n.empty() ? appBase(env) : n;
    }

    // \.[A-Za-z0-9_+-]{1,16}
    static bool validExt(const std::string& e)
    {
        return e.size() >= 2 && e.size() <= 17 && e[0] == '.' && allOf(e.substr(1), "_+-");
    }

    // [A-Za-z][A-Za-z0-9.]{0,38}
    static bool validProgId(const std::string& p)
    {
        return !p.empty() && p.size() <= 39 && asciiAlpha(p[0]) && allOf(p, ".");
    }

    // [a-z0-9.+-]+/[A-Za-z0-9.+_-]+
    static bool validMime(const std::string& m)
    {
        const std::size_t slash = m.find('/');

        if (slash == std::string::npos || slash == 0 || slash + 1 == m.size())
        {
            return false;
        }

        const std::string type = m.substr(0, slash), sub = m.substr(slash + 1);
        const bool lowerType =
            std::all_of(type.begin(), type.end(),
                        [](char c)
                        {
                            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-';
                        });
        return lowerType && allOf(sub, ".+_-");
    }

    // [A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+
    static bool validBundleId(const std::string& id)
    {
        const std::vector<std::string> parts = Text::split(id, '.');
        return parts.size() >= 2 && std::all_of(parts.begin(), parts.end(),
                                                [](const std::string& p)
                                                {
                                                    return !p.empty() && allOf(p, "-");
                                                });
    }
};

// ---------- Windows ----------

// Order of a QMap keyed by text: UTF-16 code units.
struct Utf16Less
{
    bool operator()(const std::string& a, const std::string& b) const { return Text::toUtf16(a) < Text::toUtf16(b); }
};

// Windows "IT policy" default associations: an XML file named by
// HKLM\SOFTWARE\Policies\Microsoft\Windows\System\DefaultAssociationsConfiguration, applied at each user's next sign-in.
// Empty with *error when the existing file does not parse (the other entries in it would be lost) or a value cannot
// be carried in XML.
std::string mergeDefaultAssociations(const std::string& file, const std::string& ext, const std::string& progId,
                                     const std::string& app, std::string* error)
{
    std::map<std::string, std::pair<std::string, std::string>, Utf16Less> entries; // .ext -> (ProgId, ApplicationName)
    std::string why;

    if (const auto text = base::Fs::readFile(file, 16 << 20))
    {
        base::XmlElement old;

        if (!base::Xml::read(*text, &old, &why))
        {
            *error = file + " is not valid XML (" + why + "); it is not replaced";
            return {};
        }

        const auto attr = [](const base::XmlElement& e, const char* k)
        {
            const std::string* v = e.attribute(k);
            return v ? Text::readUtf8(*v) : std::string();
        };

        for (const base::XmlElement& e : old.children)
        {
            if (e.name == "Association")
            {
                entries[Text::lowerUnicode(attr(e, "Identifier"))] = { attr(e, "ProgId"), attr(e, "ApplicationName") };
            }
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

    for (const auto& [id, v] : entries)
    {
        root.add("Association").set("Identifier", id).set("ProgId", v.first).set("ApplicationName", v.second);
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
    Reg c;

    std::string err;
    if (!c.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    RegValue cur;
    const bool had = c.get(classes + "\\" + ext, {}, &cur) && !cur.data.empty();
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
    const std::string op = "RegisterFileAssoc", app = AssocNames::registeredAppName(env);
    const std::string file = env.sys.programData + "/" + AssocNames::appBase(env) + "/DefaultAssociations.xml";
    const std::string polKey = "HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System",
                      polName = "DefaultAssociationsConfiguration";
    Reg c;
    std::string err;

    if (!c.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    RegValue cur;
    if (c.get(polKey, polName, &cur) && !cur.data.empty() &&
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

    OpOutcome w = JournaledFile::write(env, op, file, merged, 0644);
    if (!w.ok || w.crash)
    {
        return w;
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
    const std::string hive = machine ? "HKLM" : "HKCU", classes = hive + "\\Software\\Classes",
                      op = "RegisterFileAssoc";
    std::string icon = a.flagValue("icon");
    const std::vector<std::string> words = base::Process::splitCommand(command);
    icon = icon.empty() ? winPath(words.empty() ? std::string() : words.front()) + ",0" : winPath(env.path(icon));

    if (SystemRules::hasControlChars(icon))
    {
        return OpOutcome::fail("RegisterFileAssoc: a value contains a control character");
    }

    // the ProgId: what opening a file runs, its icon, its description
    OpOutcome out;

    if (!Reg::put(env, op, classes + "\\" + progId, {}, { "sz", desc }, &out))
    {
        return out;
    }

    if (!Reg::put(env, op, classes + "\\" + progId + "\\DefaultIcon", {}, { "sz", icon }, &out))
    {
        return out;
    }

    if (!Reg::put(env, op, classes + "\\" + progId + "\\shell\\open\\command", {},
                  { "sz", Strings::windowsCommand(command) }, &out))
    {
        return out;
    }

    if (OpOutcome o = claimExtension(env, classes, ext, progId); !o.ok || o.crash)
    {
        return o;
    }

    // listed under "Open with" (after the extension's own value: undo and uninstall run backwards, so the key that
    // value may have created is emptied last and removed with it)
    if (!Reg::put(env, op, classes + "\\" + ext + "\\OpenWithProgids", progId, { "sz", "" }, &out))
    {
        return out;
    }

    // Default Apps: Capabilities + RegisteredApplications
    const std::string app = AssocNames::registeredAppName(env);
    const std::string capsRel = "Software\\" + AssocNames::appBase(env) + "\\Capabilities",
                      caps = hive + "\\" + capsRel;

    if (!Reg::put(env, op, caps, "ApplicationName", { "sz", app }, &out))
    {
        return out;
    }

    if (!Reg::put(env, op, caps, "ApplicationDescription", { "sz", desc }, &out))
    {
        return out;
    }

    if (!Reg::put(env, op, caps + "\\FileAssociations", ext, { "sz", progId }, &out))
    {
        return out;
    }

    if (!Reg::put(env, op, hive + "\\Software\\RegisteredApplications", app, { "sz", capsRel }, &out))
    {
        return out;
    }

    if (policy)
    {
        if (OpOutcome o = writePolicy(env, ext, progId); !o.ok || o.crash)
        {
            return o;
        }
    }
    else if (a.flag("default"))
    {
        // Windows 10/11 only let the user choose the default app: hand them the Settings page for this program
        const std::string param = machine ? "registeredAppMachine" : "registeredAppUser";
        env.followUps.push_back("default-apps ms-settings:defaultapps?" + param + "=" + base::Url::percentEncode(app));
    }

    if (!Reg::sandboxed(env))
    {
        WindowsShell::notifyAssociationsChanged();
    }

    return {};
}

// ---------- Linux ----------

// [Default Applications] in a mimeapps.list: sets `mime` to `value` ("" removes the line). With `onlyIfCurrent`, does
// nothing unless the current value is that (uninstall: the user may have picked another app since).
// *previous gets the value it replaced. Journaled (the file is backed up), not logged as an installed file.
class MimeApps
{
public:
    static bool setDefault(OpEnv& env, const std::string& op, const std::string& file, const std::string& mime,
                           const std::string& value, const std::string& onlyIfCurrent, std::string* previous,
                           OpOutcome* out)
    {
        std::vector<std::string> lines = read(file);
        int group = -1, at = -1, end = int(lines.size());
        find(lines, mime, &group, &at, &end);
        const std::string cur = at >= 0 ? valueOf(lines[std::size_t(at)]) : std::string();

        if (previous)
        {
            *previous = cur;
        }

        if (!onlyIfCurrent.empty() && !same(cur, onlyIfCurrent))
        {
            return true;
        }

        if (same(cur, value))
        {
            return true;
        }

        edit(lines, mime, value, group, at, end);

        bool existed = false;
        if (!env.beginWrite(op, { file, mime }, file, &existed, out))
        {
            return false;
        }

        std::string err;
        if (!Files::writeFile(file, Text::join(lines, "\n") + "\n", 0644, &err))
        {
            *out = OpOutcome::fail(err);
            return false;
        }

        env.done();
        return true;
    }

private:
    static std::vector<std::string> read(const std::string& file)
    {
        const auto text = base::Fs::readFile(file, 16 << 20);

        if (!text)
        {
            return {};
        }

        std::vector<std::string> lines = Text::split(Text::readUtf8(*text), '\n');

        if (!lines.empty() && lines.back().empty())
        {
            lines.pop_back();
        }

        return lines;
    }

    static std::string keyOf(const std::string& line) { return Text::trimmedUnicode(line.substr(0, line.find('='))); }

    static std::string valueOf(const std::string& line)
    {
        const std::size_t eq = line.find('=');
        return eq == std::string::npos ? std::string() : Text::trimmedUnicode(line.substr(eq + 1));
    }

    static void find(const std::vector<std::string>& lines, const std::string& mime, int* group, int* at, int* end)
    {
        for (int i = 0; i < int(lines.size()); ++i)
        {
            const std::string t = Text::trimmedUnicode(lines[std::size_t(i)]);

            if (t.starts_with('['))
            {
                if (*group >= 0)
                {
                    *end = i;
                    return;
                }

                if (t == "[Default Applications]")
                {
                    *group = i;
                }

                continue;
            }

            if (*group >= 0 && keyOf(t) == mime)
            {
                *at = i;
            }
        }
    }

    static bool same(std::string x, std::string y)
    {
        std::erase(x, ';');
        std::erase(y, ';');
        return Text::trimmedUnicode(x) == Text::trimmedUnicode(y);
    }

    static void edit(std::vector<std::string>& lines, const std::string& mime, const std::string& value, int group,
                     int at, int end)
    {
        if (value.empty())
        {
            if (at >= 0)
            {
                lines.erase(lines.begin() + at);
            }
        }
        else if (at >= 0)
        {
            lines[std::size_t(at)] = mime + "=" + value;
        }
        else if (group >= 0)
        {
            lines.insert(lines.begin() + end, mime + "=" + value);
        }
        else
        {
            if (!lines.empty())
            {
                lines.push_back({});
            }

            lines.push_back("[Default Applications]");
            lines.push_back(mime + "=" + value);
        }
    }
};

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

OpOutcome linuxFileAssoc(OpEnv& env, const OpArgs& a, const std::string& ext, const std::string& command,
                         const std::string& desc, const std::string& progId)
{
    const std::string desktopId = progId + ".desktop";
    const std::string apps = env.sys.home + "/.local/share/applications/" + desktopId;
    const std::string mimeXml = env.sys.home + "/.local/share/mime/packages/" + progId + ".xml";
    const std::string mime =
        a.flagValue("mime").empty() ? "application/x-" + asciiLower(ext.substr(1)) : a.flagValue("mime");

    if (!AssocNames::validMime(mime))
    {
        return OpOutcome::fail("invalid MIME type '" + mime + "'");
    }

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
    std::string why;
    const std::string xml = base::Xml::write(info, &why);

    if (xml.empty())
    {
        return OpOutcome::fail("RegisterFileAssoc: " + why);
    }

    OpOutcome r = JournaledFile::write(env, "RegisterFileAssoc", apps, desktopEntry(env, a, command, desc, mime), 0644);

    if (!r.ok || r.crash)
    {
        return r;
    }

    r = JournaledFile::write(env, "RegisterFileAssoc", mimeXml, xml, 0644);

    if (!r.ok || r.crash)
    {
        return r;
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
    { // best effort: refresh the databases so the association takes effect now
        std::string ignore;
        SystemCommand::run("update-mime-database", { env.sys.home + "/.local/share/mime" }, &ignore);
        SystemCommand::run("update-desktop-database", { Files::folderOf(base::Fs::absolutePath(apps)) }, &ignore);
    }

    return {};
}

// ---------- macOS ----------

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

// RegisterFileAssoc ext command [/desc d] [/icon file] [/progid id] [/mime type] [/bundleid id] [/machine] [/default] [/policy]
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

// ---------- uninstall replayers ----------

using Warnings = std::vector<std::string>;

// mimeapps.list: put back the previous default app, unless the user has chosen another one since.
void replayMimeDefault(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    const Json m = parseObject(e.meta);
    OpOutcome out;

    if (MimeApps::setDefault(env, "Uninstall", e.target, m["mime"].asString(), m["previous"].asString(),
                             m["ours"].asString(), nullptr, &out))
    {
        return;
    }

    if (out.crash)
    {
        crash = true;
    }
    else
    {
        warnings.push_back("could not restore the default app for " + m["mime"].asString() + ": " + out.error);
    }
}

// LaunchServices: put back the previous default app, unless another one was chosen since.
void replayLsDefault(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    const Json m = parseObject(e.meta);
    const std::string root = m["root"].asString(), ours = m["bundle"].asString(), prev = m["previous"].asString();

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

} // namespace

void registerFileAssocOps(OpRegistry& m)
{
    m.add("registerfileassoc", opRegisterFileAssoc);
    registerLogReplayer("mime_default", replayMimeDefault);
    registerLogReplayer("ls_default", replayLsDefault);
}

} // namespace updraft::uds

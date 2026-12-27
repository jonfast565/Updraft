#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

namespace updraft::uds
{

using base::Json;
using base::Text;

OpOutcome JournaledFile::write(OpEnv& env, const std::string& op, const std::string& path, std::string_view data,
                               int mode)
{
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(op, { path }, path, &existed, &out))
    {
        return out;
    }

    std::string err;
    if (!Files::writeFile(path, data, mode, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    env.logInstall("file", path);
    return {};
}

bool SystemCommand::run(const std::string& program, const std::vector<std::string>& args, std::string* err)
{
    base::Process::Options o;
    o.timeoutMs = 60000;
    const base::Process::Outcome r = base::Process::run(program, args, o);

    if (r.ok())
    {
        return true;
    }

    if (err)
    {
        *err = Text::trimmed(program + " " + Text::join(args, " ") +
                             " failed: " + (r.error.empty() ? Text::trimmed(r.output) : r.error));
    }

    return false;
}

Json SystemCommand::undo(const SystemRules::Commands& cmds)
{
    Json arr = Json::Array{};

    for (const SystemRules::Command& c : cmds)
    {
        Json words = Json::Array{};

        for (const std::string& w : c)
        {
            words.push(w);
        }

        arr.push(std::move(words));
    }

    return Json().set("k", "os_cmd").set("cmds", std::move(arr));
}

std::string SystemCommand::applyUndo(const Json& a)
{
    std::vector<std::string> errors;

    for (const Json& v : a["cmds"].array())
    {
        std::vector<std::string> c;

        for (const Json& s : v.array())
        {
            c.push_back(s.asString());
        }

        if (c.empty())
        {
            continue;
        }

        std::string err;
        if (!run(c.front(), { c.begin() + 1, c.end() }, &err))
        {
            errors.push_back(err);
        }
    }

    return Text::join(errors, "\n");
}

std::string SystemCommand::applyServiceRemove(const Json& a)
{
    const std::string &root = a["root"].asString(), &name = a["name"].asString();
    std::string err;

    if (root.empty())
    {
        if (!kWindowsNative)
        {
            return "service removal needs native Windows support";
        }

        return run("sc.exe", { "delete", name }, &err) ? std::string() : err;
    }

    const auto reg = Registry::open(root, &err);

    if (!reg)
    {
        return err;
    }

    return reg->removeTree("HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name, &err) ? std::string() : err;
}

// ---------- LaunchServices (macOS) ----------

namespace
{

std::string standIn(const std::string& root)
{
    return root + "/launchservices.json";
}

// The stand-in file; an empty object when there is none. False (it is left as it is) when it does not parse.
bool load(const std::string& root, Json* out, std::string* err)
{
    *out = Json::Object{};

    if (!base::Fs::existsAny(standIn(root)))
    {
        return true;
    }

    std::string why;

    const auto text = base::Fs::readFile(standIn(root), 16u << 20, &why);
    const auto j = text ? Json::parse(*text, &why) : std::nullopt;
    if (j && j->isObject())
    {
        *out = *j;
        return true;
    }

    if (err)
    {
        *err = standIn(root) + " is not a LaunchServices stand-in (" + (why.empty() ? "not an object" : why) +
               "); it is left as it is";
    }

    return false;
}

bool save(const std::string& root, const Json& o, std::string* err)
{
    return base::Fs::makeDirs(root, err) && base::Fs::writeFileAtomic(standIn(root), o.dump(4) + "\n", err);
}

} // namespace

bool LaunchServices::registerApp(const std::string& root, const std::string& appPath, std::string* err)
{
    if (root.empty())
    {
        return nativeRegister(appPath, err);
    }

    Json o;

    if (!load(root, &o, err))
    {
        return false;
    }

    Json reg = o["registered"].isArray() ? o["registered"] : Json(Json::Array{});
    bool known = false;

    for (const Json& p : reg.array())
    {
        known = known || p.asString() == appPath;
    }

    if (!known)
    {
        reg.push(appPath);
    }

    o.set("registered", std::move(reg));
    return save(root, o, err);
}

std::string LaunchServices::defaultHandler(const std::string& root, const std::string& ext)
{
    if (root.empty())
    {
        return nativeDefault(ext);
    }

    Json o;

    if (!load(root, &o, nullptr))
    {
        return {};
    }

    return o["defaults"][Text::lowerUnicode(ext)].asString();
}

bool LaunchServices::setDefaultHandler(const std::string& root, const std::string& ext, const std::string& bundleId,
                                       std::string* err, bool* pending)
{
    if (pending)
    {
        *pending = false;
    }

    if (root.empty())
    {
        return nativeSetDefault(ext, bundleId, err, pending);
    }

    Json o;

    if (!load(root, &o, err))
    {
        return false;
    }

    Json::Object entries = o["defaults"].object(); // empty when absent

    if (bundleId.empty())
    {
        entries.erase(Text::lowerUnicode(ext));
    }
    else
    {
        entries[Text::lowerUnicode(ext)] = bundleId;
    }

    o.set("defaults", Json(std::move(entries)));
    return save(root, o, err);
}

Json LaunchServices::undoDefault(const std::string& root, const std::string& ext, const std::string& previous)
{
    return Json().set("k", "ls_default").set("root", root).set("ext", ext).set("bundle", previous);
}

std::string LaunchServices::applyUndo(const Json& a)
{
    const std::string &root = a["root"].asString(), &ext = a["ext"].asString(), &prev = a["bundle"].asString();

    if (root.empty() && prev.empty())
    {
        return {}; // the real system cannot "unset" a default; the app's removal does
    }

    std::string err;
    return setDefaultHandler(root, ext, prev, &err) ? std::string() : err;
}

#if !defined(__APPLE__)
bool LaunchServices::nativeRegister(const std::string&, std::string* err)
{
    if (err)
    {
        *err = "LaunchServices is only available on macOS";
    }

    return false;
}

std::string LaunchServices::nativeDefault(const std::string&)
{
    return {};
}

bool LaunchServices::nativeSetDefault(const std::string&, const std::string&, std::string* err, bool*)
{
    if (err)
    {
        *err = "LaunchServices is only available on macOS";
    }

    return false;
}
#endif

#if !(defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32))
void WindowsShell::broadcastEnvironmentChange() {}

void WindowsShell::notifyAssociationsChanged() {}

bool WindowsShell::writeShortcut(const std::string&, const std::string&, const std::string&, const std::string&,
                                 const std::string&, const std::string&, std::string* err)
{
    if (err)
    {
        *err = "Windows shortcuts need a build with UPDRAFT_WINDOWS_SUPPORT=ON on Windows";
    }

    return false;
}
#endif

} // namespace updraft::uds

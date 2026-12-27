// Registry ops (WriteReg*, ReadRegStr, DeleteRegValue, DeleteRegKey) and the uninstall of what they wrote.
// Windows-targeted scripts run against the SystemContext's registry store in sandboxes and against the real
// registry only in UPDRAFT_WINDOWS_SUPPORT builds.
#include "BuiltinOps.h"
#include "Platform.h"

#include "updraft/base/Text.h"
#include "updraft/uds/SystemProbe.h"

namespace updraft::uds
{

using base::Text;

std::string Reg::needNativeOrSandbox(const OpEnv& env)
{
    if (env.os == "windows" && !sandboxed(env) && !kWindowsNative)
    {
        return "this build has no native Windows support (configure with -DUPDRAFT_WINDOWS_SUPPORT=ON)";
    }

    return {};
}

std::string Reg::nativeInstDir(const OpEnv& env, const std::string& text)
{
    const std::string dir = env.var("INSTDIR");
    return sandboxed(env) || dir.empty() ? text : Text::replaceAll(text, dir, SystemProbe::nativeSeparators(dir));
}

bool Reg::open(const OpEnv& env, std::string* err)
{
    *err = needNativeOrSandbox(env);

    if (!err->empty())
    {
        return false;
    }

    m_root = env.sys.sysRoot;
    m_store = Registry::open(m_root, err);
    return bool(m_store);
}

bool Reg::put(OpEnv& env, const std::string& op, const std::string& key, const std::string& name, const RegValue& v,
              OpOutcome* out, bool owned)
{
    Reg c;
    std::string err;

    if (!c.open(env, &err))
    {
        *out = OpOutcome::fail(err);
        return false;
    }

    RegValue old;
    const bool had = c.get(key, name, &old);
    const bool keyExisted = c.keyExists(key);
    if (!env.record(op, { key, name }, c.valueUndo(key, name, had ? &old : nullptr, keyExisted)))
    {
        *out = env.abortOutcome();
        return false;
    }

    if (!c.set(key, name, v, &err))
    {
        *out = OpOutcome::fail(err);
        return false;
    }

    env.done();

    if (owned)
    {
        base::Json meta = base::Json::Object{};
        meta.set("name", name);
        meta.set("data", v.data);
        env.logInstall("reg_owned", key, meta.dump());
    }
    else
    {
        env.logInstall("reg", key, name);
    }

    return true;
}

namespace
{

OpOutcome writeReg(OpEnv& env, const OpArgs& a, const std::string& type)
{
    const std::string key = Registry::key(a.a[0], a.a[1]);

    if (key.empty())
    {
        return OpOutcome::fail("invalid registry key '" + a.a[0] + "\\" + a.a[1] +
                               "' (hive must be HKLM, HKCU or HKCR)");
    }

    std::uint64_t n = 0;
    const bool number = type == "dword" || type == "qword";

    if (number && (!Text::toUInt64(a.a[3], &n) || (type == "dword" && n > 0xFFFFFFFFu)))
    {
        return OpOutcome::fail("'" + a.a[3] + "' is not a valid " + type + " value");
    }

    OpOutcome out;
    return Reg::put(env, "WriteReg", key, a.a[2], { type, number ? a.a[3] : Reg::nativeInstDir(env, a.a[3]) }, &out)
               ? OpOutcome{}
               : out;
}

OpOutcome opReadRegStr(OpEnv& env, const OpArgs& a)
{
    Reg c;

    std::string err;
    if (!c.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    const std::string key = Registry::key(a.a[1], a.a[2]);

    if (key.empty())
    {
        return OpOutcome::fail("invalid registry key");
    }

    RegValue v;
    const bool found = c.get(key, a.a[3], &v);
    env.setVar(a.a[0], found ? Text::readUtf8(v.data) : std::string());
    env.setVar("LASTERROR", found ? "0" : "1");
    return {};
}

OpOutcome opDeleteRegValue(OpEnv& env, const OpArgs& a)
{
    Reg c;
    std::string err;

    if (!c.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    const std::string key = Registry::key(a.a[0], a.a[1]);

    if (key.empty())
    {
        return OpOutcome::fail("invalid registry key");
    }

    RegValue old;

    if (!c.get(key, a.a[2], &old))
    {
        return {}; // nothing to delete
    }

    if (!env.record("DeleteRegValue", { key, a.a[2] }, c.valueUndo(key, a.a[2], &old, true)))
    {
        return env.abortOutcome();
    }

    if (!c.removeValue(key, a.a[2], &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    return {};
}

OpOutcome opDeleteRegKey(OpEnv& env, const OpArgs& a)
{
    Reg c;
    std::string err;

    if (!c.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    const std::string key = Registry::key(a.a[0], a.a[1]);

    if (key.empty() || !Text::contains(key, "\\"))
    {
        return OpOutcome::fail("refusing to delete a registry hive root");
    }

    if (!c.keyExists(key))
    {
        return {};
    }

    if (!env.record("DeleteRegKey", { key }, c.treeUndo(key)))
    {
        return env.abortOutcome();
    }

    if (!c.removeTree(key, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    return {};
}

using Warnings = std::vector<std::string>;

// Removes one value with an undo record, then the key when that left it empty.
bool removeLogged(OpEnv& env, Reg& c, const std::string& key, const std::string& name, const RegValue& cur,
                  Warnings& warnings, bool& crash)
{
    if (!env.record("Uninstall", { key, name }, c.valueUndo(key, name, &cur, true)))
    {
        crash = env.crashed;
        return false;
    }

    std::string err;
    if (!c.removeValue(key, name, &err))
    {
        warnings.push_back(err);
        return false;
    }

    env.done();
    c.removeKeyIfEmpty(key);
    return true;
}

bool openFor(OpEnv& env, Reg& c, const InstallLogEntry& e, Warnings& warnings)
{
    std::string err;

    if (c.open(env, &err))
    {
        return true;
    }

    warnings.push_back("could not open registry for " + e.target + ": " + err);
    return false;
}

void replayReg(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    Reg c;

    if (!openFor(env, c, e, warnings))
    {
        return;
    }

    RegValue old;
    if (c.get(e.target, e.meta, &old))
    {
        removeLogged(env, c, e.target, e.meta, old, warnings, crash);
    }
}

// A shared value (an extension's default ProgId): removed only while it still holds what this product wrote.
void replayRegOwned(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    const auto meta = base::Json::parse(e.meta);
    const base::Json m = meta && meta->isObject() ? *meta : base::Json(base::Json::Object{});
    const std::string& name = m["name"].asString();
    Reg c;

    if (!openFor(env, c, e, warnings))
    {
        return;
    }

    RegValue cur;

    if (!c.get(e.target, name, &cur) || !Text::equalsIgnoreCase(Text::readUtf8(cur.data), m["data"].asString()))
    {
        return; // taken over since
    }

    if (removeLogged(env, c, e.target, name, cur, warnings, crash) && !Reg::sandboxed(env))
    {
        WindowsShell::notifyAssociationsChanged();
    }
}

} // namespace

void registerRegistryOps(OpRegistry& m)
{
    m.add("writeregstr",
          [](OpEnv& e, const OpArgs& a)
          {
              return writeReg(e, a, "sz");
          });
    m.add("writeregexpandstr",
          [](OpEnv& e, const OpArgs& a)
          {
              return writeReg(e, a, "expand");
          });
    m.add("writeregdword",
          [](OpEnv& e, const OpArgs& a)
          {
              return writeReg(e, a, "dword");
          });
    m.add("writeregqword",
          [](OpEnv& e, const OpArgs& a)
          {
              return writeReg(e, a, "qword");
          });
    m.add("readregstr", opReadRegStr);
    m.add("deleteregvalue", opDeleteRegValue);
    m.add("deleteregkey", opDeleteRegKey);
    registerLogReplayer("reg", replayReg);
    registerLogReplayer("reg_owned", replayRegOwned);
}

} // namespace updraft::uds

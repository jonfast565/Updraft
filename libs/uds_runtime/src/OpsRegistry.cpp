// Registry ops (WriteReg*, ReadRegStr, DeleteRegValue, DeleteRegKey) and the uninstall of what they wrote.
// Windows-targeted scripts run against the SystemContext's registry store in sandboxes and against the real
// registry only in UPDRAFT_WINDOWS_SUPPORT builds.
#include "BuiltinOps.h"
#include "Reg.h"
#include "updraft/base/Text.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/SystemProbe.h"
#include "WindowsShell.h"

namespace updraft::uds
{

using base::Text;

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
    Reg reg;

    std::string err;
    if (!reg.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    const std::string key = Registry::key(a.a[1], a.a[2]);

    if (key.empty())
    {
        return OpOutcome::fail("invalid registry key");
    }

    RegValue value;
    const bool found = reg.get(key, a.a[3], &value);

    env.setVar(a.a[0], found ? Text::readUtf8(value.data) : std::string());
    env.setVar("LASTERROR", found ? "0" : "1");
    return {};
}

OpOutcome opDeleteRegValue(OpEnv& env, const OpArgs& a)
{
    Reg reg;
    std::string err;

    if (!reg.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    const std::string key = Registry::key(a.a[0], a.a[1]);

    if (key.empty())
    {
        return OpOutcome::fail("invalid registry key");
    }

    RegValue old;

    if (!reg.get(key, a.a[2], &old))
    {
        return {}; // nothing to delete
    }

    if (!env.record("DeleteRegValue", { key, a.a[2] }, reg.valueUndo(key, a.a[2], &old, true)))
    {
        return env.abortOutcome();
    }

    if (!reg.removeValue(key, a.a[2], &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    return {};
}

OpOutcome opDeleteRegKey(OpEnv& env, const OpArgs& a)
{
    Reg reg;
    std::string err;

    if (!reg.open(env, &err))
    {
        return OpOutcome::fail(err);
    }

    const std::string key = Registry::key(a.a[0], a.a[1]);

    if (key.empty() || !Text::contains(key, "\\"))
    {
        return OpOutcome::fail("refusing to delete a registry hive root");
    }

    if (!reg.keyExists(key))
    {
        return {};
    }

    if (!env.record("DeleteRegKey", { key }, reg.treeUndo(key)))
    {
        return env.abortOutcome();
    }

    if (!reg.removeTree(key, &err))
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
    Reg reg;

    if (!openFor(env, reg, e, warnings))
    {
        return;
    }

    RegValue old;
    if (reg.get(e.target, e.meta, &old))
    {
        removeLogged(env, reg, e.target, e.meta, old, warnings, crash);
    }
}

// A shared value (an extension's default ProgId): removed only while it still holds what this product wrote.
void replayRegOwned(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    const auto meta = base::Json::parse(e.meta);
    const base::Json json = meta && meta->isObject() ? *meta : base::Json(base::Json::Object{});
    const std::string& name = json["name"].asString();
    Reg reg;

    if (!openFor(env, reg, e, warnings))
    {
        return;
    }

    RegValue cur;

    if (!reg.get(e.target, name, &cur) || !Text::equalsIgnoreCase(Text::readUtf8(cur.data), json["data"].asString()))
    {
        return; // taken over since
    }

    if (removeLogged(env, reg, e.target, name, cur, warnings, crash) && !Reg::sandboxed(env))
    {
        WindowsShell::notifyAssociationsChanged();
    }
}

}

void registerRegistryOps(OpRegistry& m)
{
    const auto cap = [](OpEnv& e, const OpArgs& a)
    {
        return writeReg(e, a, "sz");
    };

    m.add("writeregstr", cap);

    const auto writeExpanded = [](OpEnv& e, const OpArgs& a)
    {
        return writeReg(e, a, "expand");
    };

    m.add("writeregexpandstr", writeExpanded);

    const auto writeDword = [](OpEnv& e, const OpArgs& a)
    {
        return writeReg(e, a, "dword");
    };

    m.add("writeregdword", writeDword);

    const auto writeQword = [](OpEnv& e, const OpArgs& a)
    {
        return writeReg(e, a, "qword");
    };

    m.add("writeregqword", writeQword);
    m.add("readregstr", opReadRegStr);
    m.add("deleteregvalue", opDeleteRegValue);
    m.add("deleteregkey", opDeleteRegKey);
    registerLogReplayer("reg", replayReg);
    registerLogReplayer("reg_owned", replayRegOwned);
}

} // namespace updraft::uds

#include "Reg.h"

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
    Reg reg;
    std::string err;

    if (!reg.open(env, &err))
    {
        *out = OpOutcome::fail(err);

        return false;
    }

    RegValue old;
    const bool had = reg.get(key, name, &old);
    const bool keyExisted = reg.keyExists(key);
    if (!env.record(op, { key, name }, reg.valueUndo(key, name, had ? &old : nullptr, keyExisted)))
    {
        *out = env.abortOutcome();

        return false;
    }

    if (!reg.set(key, name, v, &err))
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

} // namespace updraft::uds

// +--------------------------------------------------------------------------------------------------+
// | File:        Reg.h                                                                               |
// | Description: The registry store an op works on: the SystemContext's stand-in in a sandbox, the   |
// |              real one in native Windows builds.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"

#include <string>

namespace updraft::uds
{

// The registry store an op works on: the SystemContext's stand-in in a sandbox, the real one in native Windows builds.
class Reg
{
public:
    static bool sandboxed(const OpEnv& env) { return !env.sys.sysRoot.empty(); }

    // Why a Windows-targeted op cannot run here ("" when it can): it needs a sandbox or a native Windows build.
    static std::string needNativeOrSandbox(const OpEnv& env);
    // What Windows reads from the registry by itself, such as a command to run at login: it skips one that has $INSTDIR
    // with slashes, and says nothing. So $INSTDIR gets backslashes there on a real system.
    static std::string nativeInstDir(const OpEnv& env, const std::string& text);
    bool open(const OpEnv& env, std::string* err);

    bool get(const std::string& key, const std::string& name, RegValue* v) const { return m_store->get(key, name, v); }

    bool keyExists(const std::string& key) const { return m_store->keyExists(key); }

    bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) const
    {
        return m_store->set(key, name, v, err);
    }

    bool removeValue(const std::string& key, const std::string& name, std::string* err) const
    {
        return m_store->removeValue(key, name, err);
    }

    bool removeTree(const std::string& key, std::string* err) const { return m_store->removeTree(key, err); }

    void removeKeyIfEmpty(const std::string& key) const { m_store->removeKeyIfEmpty(key); }

    Undo::List valueUndo(const std::string& key, const std::string& name, const RegValue* old, bool keyExisted) const
    {
        return { Registry::valueUndo(m_root, key, name, old, keyExisted) };
    }

    Undo::List treeUndo(const std::string& key) const { return { Registry::treeUndo(m_root, m_store->snapshot(key)) }; }

    // Journaled single value write. Returns false with `out` set when the op must stop.
    // `owned`: uninstall removes the value only while it still holds what was written here (shared values such as an
    // extension's default ProgId, which another program may have taken over since).
    static bool put(OpEnv& env, const std::string& op, const std::string& key, const std::string& name,
                    const RegValue& v, OpOutcome* out, bool owned = false);

private:
    std::unique_ptr<RegistryStore> m_store;
    std::string m_root;
};

} // namespace updraft::uds

#pragma once
#include "updraft/uds_runtime/Export.h"

#include "updraft/base/Json.h"

#include <map>
#include <memory>
#include <string>

namespace updraft::uds
{

// A registry value. UTF-8 text; `type` is sz | expand | dword | qword | multi (lines joined by '\n') | bin (base64).
struct UPDRAFT_UDS_RUNTIME_EXPORT RegValue
{
    std::string type = "sz";
    std::string data;
    bool operator==(const RegValue&) const = default;
};

// Snapshot of a key and its subkeys: lower-cased key path -> (lower-cased value name -> value).
using RegTree = std::map<std::string, std::map<std::string, RegValue>>;

// Strategy: the Windows registry (native, only when built with UPDRAFT_WINDOWS_SUPPORT) or a JSON file under the
// SystemContext root (sandboxes, tests, and non-Windows hosts running a Windows-targeted script). Keys and names are
// case-insensitive (Unicode lower case), as in the real registry.
class UPDRAFT_UDS_RUNTIME_EXPORT RegistryStore
{
public:
    virtual ~RegistryStore() = default;
    virtual bool get(const std::string& key, const std::string& name, RegValue* out) = 0;
    virtual bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) = 0;
    virtual bool removeValue(const std::string& key, const std::string& name, std::string* err) = 0;
    virtual bool keyExists(const std::string& key) = 0;
    virtual RegTree snapshot(const std::string& key) = 0; // key + subkeys
    virtual bool removeTree(const std::string& key, std::string* err) = 0;
    virtual bool restoreTree(const RegTree& tree, std::string* err) = 0;
    virtual bool removeKeyIfEmpty(const std::string& key) = 0;
};

class UPDRAFT_UDS_RUNTIME_EXPORT Registry
{
public:
    // `sysRoot` empty = the real system. nullptr (and *err) when no registry exists here, or when the sandbox's
    // registry file does not parse (it is not overwritten).
    static std::unique_ptr<RegistryStore> open(const std::string& sysRoot, std::string* err);
    // Canonical form "HKLM\Sub\Key" (hive validated, slashes normalised). Empty on invalid input.
    static std::string key(const std::string& hive, const std::string& subkey);
    static std::string fold(const std::string& keyOrName); // the case-insensitive form keys and names are stored in

    // Undo actions: put a value back (or remove it, and its key when the op created that), restore a removed tree.
    static base::Json valueUndo(const std::string& root, const std::string& key, const std::string& name,
                                const RegValue* old, bool keyExisted);
    static base::Json treeUndo(const std::string& root, const RegTree& tree);
    static std::string applyUndo(const base::Json& action); // reg_value / reg_tree

    static base::Json treeToJson(const RegTree& t);
    static bool treeFromJson(const base::Json& j, RegTree* out); // false when the shape is wrong
};

// Undo handler for the reg_value / reg_tree / service_remove / os_cmd / ls_default kinds (called from Undo::apply).
UPDRAFT_UDS_RUNTIME_EXPORT std::string applyPlatformUndo(const base::Json& action, bool* handled);

} // namespace updraft::uds

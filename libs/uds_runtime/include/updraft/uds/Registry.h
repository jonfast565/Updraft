// +--------------------------------------------------------------------------------------------------+
// | File:        Registry.h                                                                          |
// | Description: Opens the Windows registry or a sandbox's stand-in for it, and makes and applies    |
// |              its undo actions.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds_runtime/Export.h"

#include <map>
#include <memory>
#include <string>

namespace updraft::uds
{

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
    static bool treeFromJson(const base::Json& json, RegTree* out); // false when the shape is wrong

private:
    static bool valuesFromJson(const base::Json& values, std::map<std::string, RegValue>* out);
};

// Undo handler for the reg_value / reg_tree / service_remove / os_cmd / ls_default kinds (called from Undo::apply).
UPDRAFT_UDS_RUNTIME_EXPORT std::string applyPlatformUndo(const base::Json& action, bool* handled);

} // namespace updraft::uds

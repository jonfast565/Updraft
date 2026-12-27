// +--------------------------------------------------------------------------------------------------+
// | File:        RegistryStore.h                                                                     |
// | Description: Strategy: the Windows registry (native, only when built with                        |
// |              UPDRAFT_WINDOWS_SUPPORT) or a JSON file under the SystemContext root (sandboxes,    |
// |              tests, and non-Windows hosts running a Windows-targeted script).                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/RegValue.h"
#include "updraft/uds_runtime/Export.h"

#include <map>
#include <string>

namespace updraft::uds
{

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

} // namespace updraft::uds

// +--------------------------------------------------------------------------------------------------+
// | File:        Registry.h                                                                          |
// | Description: Keys are written "HKLM\Software\Acme".                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/RegValue.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// Keys are written "HKLM\Software\Acme".
class UPDRAFT_LEGACY_EXPORT Registry
{
public:
    virtual ~Registry() = default;
    virtual std::optional<RegValue> read(const std::string& key, const std::string& name) const = 0;
    virtual bool write(const std::string& key, const std::string& name, const RegValue& value) = 0; // makes the key
    virtual bool remove(const std::string& key, const std::string& name) = 0;
    virtual bool exists(const std::string& key) const = 0;
    virtual bool create(const std::string& key) = 0;
    virtual bool removeKey(const std::string& key) = 0; // only one without keys and values in it
    virtual std::vector<std::string> names(const std::string& key) const = 0;
    virtual std::vector<std::string> keys(const std::string& key) const = 0;

    // "" for anything but a key in HKLM, HKCU or HKCR.
    static std::string key(std::string_view hive, std::string_view path);
};

} // namespace updraft::legacy

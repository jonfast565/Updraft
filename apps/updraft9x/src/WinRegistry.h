// +--------------------------------------------------------------------------------------------------+
// | File:        WinRegistry.h                                                                       |
// | Description: The Windows registry for the old clients, optionally the 64-bit view that 32-bit    |
// |              programs don't see.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/RegValue.h"
#include "updraft/legacy/Registry.h"

#include <windows.h>

namespace updraft::win9x
{

class WinRegistry : public legacy::Registry
{
public:
    // `whole`: Windows' own values on a 64-bit Windows, too, which otherwise shows this program a copy for 32-bit ones.
    explicit WinRegistry(bool whole = false)
        : m_whole(whole)
    {}

    std::optional<legacy::RegValue> read(const std::string& key, const std::string& name) const override;
    bool write(const std::string& key, const std::string& name, const legacy::RegValue& value) override;
    bool remove(const std::string& key, const std::string& name) override;
    bool exists(const std::string& key) const override;
    bool create(const std::string& key) override;
    bool removeKey(const std::string& key) override;
    std::vector<std::string> names(const std::string& key) const override;
    std::vector<std::string> keys(const std::string& key) const override;

private:
    unsigned long more() const;
    bool m_whole;
};

} // namespace updraft::win9x

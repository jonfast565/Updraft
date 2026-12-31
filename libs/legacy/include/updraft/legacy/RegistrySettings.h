// +--------------------------------------------------------------------------------------------------+
// | File:        RegistrySettings.h                                                                  |
// | Description: Windows: keeps registry values as the system settings say, in the old clients.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/RegValue.h"
#include "updraft/model/SystemPart.h"
#include "updraft/stuffit/Charset.h"

#include <cstdio>
#include <string>

namespace updraft::legacy
{

class UPDRAFT_LEGACY_EXPORT RegistrySettings : public SystemPart
{
public:
    RegistrySettings(Registry& registry, Charset::Name charset)
        : m_registry(registry),
          m_charset(charset)
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    RegValue wanted(const SystemItem& item) const;
    std::string key(const SystemItem& item) const;

    std::string native(const std::string& text) const { return Charset::fromUtf8(text, m_charset); }

    Registry& m_registry;
    Charset::Name m_charset;
};

} // namespace updraft::legacy

#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/SystemAccess.h"
#include "updraft/model/SystemKeeper.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// The settings below `system` on an old computer: files, registry values and NT's services, kept by the agent's own SystemKeeper.
class UPDRAFT_LEGACY_EXPORT SystemSettings
{
public:
    static bool possible(std::string_view path, const Host& host);           // a setting below `system`
    static SystemKeeper::Parts parts(Host& host, const std::string& folder); // `folder`: the client's own
};

class UPDRAFT_LEGACY_EXPORT ServiceSettings : public SystemPart
{
public:
    explicit ServiceSettings(const SystemAccess& access)
        : m_access(access)
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    std::string bring(const std::string& name, bool up, int start) const;
    const SystemAccess& m_access;
};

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

class UPDRAFT_LEGACY_EXPORT FileSettings : public SystemPart
{
public:
    static constexpr std::int64_t kMost = 1 << 20; // of a file that would be replaced

    FileSettings(Host& host, const SystemAccess& access, std::string folder)
        : m_host(host),
          m_access(access),
          m_folder(std::move(folder))
    {}

    Seen look(const SystemItem& item) override;
    Done keep(const SystemItem& item, const base::Json& now) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

    bool same(const base::Json& a, const base::Json& b) const override { return a["sha256"] == b["sha256"]; }

    void tidy(const std::vector<base::Json>& kept) override;

private:
    std::string native(const std::string& path) const; // "" when this system can't write that name
    bool updrafts(const std::string& path) const;
    std::string store() const;
    std::string kept(const std::string& sha256) const; // short enough for a disk with names of 8 and 3 letters
    std::optional<std::string> read(const std::string& path) const;
    std::string write(const std::string& path, const std::string& text, const std::string& rights) const;
    std::string putBack(const std::string& path, const base::Json& before) const;
    std::string restart(const std::string& service) const;
    Host& m_host;
    const SystemAccess& m_access;
    std::string m_folder;
};

} // namespace updraft::legacy

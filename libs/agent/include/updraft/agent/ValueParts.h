#pragma once
// What is a value in a settings file, in the registry or in a Mac's preferences, for SystemKeeper: the screen lock, automatic updates, and
// single values the fleet names itself.

#include "updraft/agent/Export.h"
#include "updraft/agent/SystemHost.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT RegistryPart : public SystemPart
{
public:
    explicit RegistryPart(WindowsHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    WindowsHost m_host;
};

class UPDRAFT_AGENT_EXPORT PreferencePart : public SystemPart
{
public:
    explicit PreferencePart(SystemHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    static base::Json wanted(const SystemItem& item);
    SystemHost m_host;
};

// Several registry values that belong together. `now`: name -> what WindowsHost::get() says.
class UPDRAFT_AGENT_EXPORT WindowsValues : public SystemPart
{
public:
    explicit WindowsValues(WindowsHost host)
        : m_host(std::move(host))
    {}

    Done restore(const SystemItem& item, const base::Json& before) override;

protected:
    Done put(const char* key, const std::map<std::string, std::int64_t>& values);
    base::Json read(const char* key, const std::vector<std::string>& names) const;
    virtual const char* key() const = 0;
    WindowsHost m_host;
};

// How long nobody has to touch it. Windows reads it when it starts.
class UPDRAFT_AGENT_EXPORT WindowsScreenLock : public WindowsValues
{
public:
    using WindowsValues::WindowsValues;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    const char* key() const override { return "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System"; }
};

// Windows installs its updates by itself unless a policy says otherwise. Updates that are held or paused have values of their own and stay so.
class UPDRAFT_AGENT_EXPORT WindowsUpdates : public WindowsValues
{
public:
    using WindowsValues::WindowsValues;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    const char* key() const override { return "SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU"; }
};

// Settings files and timers of Linux. `now`: {"files": {path: its text or null}, "units": {name: whether it is on}}
class UPDRAFT_AGENT_EXPORT LinuxFiles : public SystemPart
{
public:
    explicit LinuxFiles(SystemHost host)
        : m_host(std::move(host))
    {}

    Done restore(const SystemItem& item, const base::Json& before) override;

protected:
    base::Json read(const std::vector<std::string>& files, const std::vector<std::string>& units,
                    std::string* why) const;
    Done write(const std::map<std::string, std::string>& files, const std::vector<std::string>& units) const;

    virtual std::string settled() const
    {
        return {};
    } // after files were changed: "" or why the system doesn't take them

    SystemHost m_host;
};

// GNOME and KDE, whichever is installed; both when both are.
class UPDRAFT_AGENT_EXPORT LinuxScreenLock : public LinuxFiles
{
public:
    using LinuxFiles::LinuxFiles;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    bool gnome() const { return m_host.has("/usr/bin/gnome-shell") && m_host.has("/usr/bin/dconf"); }

    bool kde() const { return m_host.has("/usr/bin/plasmashell"); }

    bool gnomeLocks(int seconds) const;
    IniText::Groups gnomeValues(std::string* why) const;
    int gnomeSeconds(int minutes) const;
    int kdeMinutes(int minutes) const;
    bool kdeLocks(int minutes) const;
    std::vector<std::string> files() const;
    std::string settled() const override;
};

class UPDRAFT_AGENT_EXPORT LinuxUpdates : public LinuxFiles
{
public:
    using LinuxFiles::LinuxFiles;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    enum class How
    {
        None,
        Apt,
        Dnf,
        Dnf5
    };
    How how() const;
    bool on(How how) const;
};

class UPDRAFT_AGENT_EXPORT MacUpdates : public SystemPart
{
public:
    explicit MacUpdates(SystemHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;
    bool same(const base::Json& a, const base::Json& b) const override;

private:
    static bool on(const char* key, const base::Json& value);
    SystemHost m_host;
};

// The parts of the machine this runs on. `ours`: other programs that work for Updraft here.
class UPDRAFT_AGENT_EXPORT SystemParts
{
public:
    static SystemKeeper::Parts here(const SystemKeeper::Cancelled& cancelled, const std::vector<std::string>& ours);

private:
    static WindowsHost windows(); // SystemWindows.cpp
};

} // namespace updraft::agent

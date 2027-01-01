// +--------------------------------------------------------------------------------------------------+
// | File:        Address.h                                                                           |
// | Description: A place updates come from, or one file there: a folder, or a server that hands the  |
// |              same folder out over HTTP or gopher.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Paths.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// A place updates come from, or one file there: a folder, or a server that hands the same folder out over HTTP or
// gopher. Neither is encrypted; https is, on systems that can do it. Nothing that arrives is believed before its
// signature and SHA-256 are checked.
class UPDRAFT_LEGACY_EXPORT Address
{
public:
    enum class Kind
    {
        Folder,
        Http,
        Https,
        Gopher
    };

    Address()
        : m_paths(Paths::Style::Posix)
    {}

    // source.url: file:///D:/updates, http://server:8445/updates, gopher://server:7070/1/updates. nullopt with *why.
    // https: only where this client speaks it (`secure`, Host::speaksHttps).
    static std::optional<Address> parse(std::string_view url, const Paths& paths, std::string* why,
                                        bool secure = false);

    static std::optional<std::uint32_t> ipv4(std::string_view server); // "10.0.2.2" -> 0x0a000202; nullopt for a name

    Address under(std::string_view name) const;    // one name deeper; `name` is a Paths::validName
    Address beside(std::string_view ending) const; // the same file with more at the end, such as ".sig"

    // Where a server says the file is instead: never from https to less, and only on the servers of stayOn, when it
    // names any.
    std::optional<Address> redirected(std::string_view location, std::string* why) const;

    void stayOn(std::vector<std::string> servers) { m_servers = std::move(servers); }

    Kind kind() const { return m_kind; }

    const std::string& path() const
    {
        return m_path;
    } // the folder's path here; http: still encoded; gopher: the selector

    const std::string& server() const { return m_server; } // "" for a folder

    int port() const { return m_port; }

    bool isOn(const Address& other) const // the same server
    {
        return web() && m_kind == other.m_kind && m_server == other.m_server && m_port == other.m_port;
    }

    Address on(const Address& other) const; // the same file on that server

    bool web() const { return m_kind == Kind::Http || m_kind == Kind::Https; }

    int usualPort() const { return m_kind == Kind::Http ? 80 : m_kind == Kind::Https ? 443 : 70; }

    std::string text() const; // for a person to read

private:
    explicit Address(const Paths& paths)
        : m_paths(paths)
    {}

    static bool plainServer(std::string_view name);
    static std::optional<std::string> folderOn(Kind kind, std::string path, std::string* why);

    Paths m_paths;
    Kind m_kind = Kind::Folder;
    std::string m_path;
    std::string m_server;
    int m_port = 0;
    std::vector<std::string> m_servers;
    bool m_file = false; // or a folder on the way to one: not where the updates begin
};

} // namespace updraft::legacy

// +--------------------------------------------------------------------------------------------------+
// | File:        UpdateFolder.h                                                                      |
// | Description: Hands out a signed update folder (updraftctl release create --to dir:FOLDER),       |
// |              installers and scripts included, so agents need no other server: at /updates/ of    |
// |              this server, and for old systems, which cannot do today's HTTPS, over plain HTTP    |
// |              and gopher on ports of their own.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/gopher_server/GopherServer.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Hands out a signed update folder (updraftctl release create --to dir:FOLDER), installers and scripts included, so
// agents need no other server: at /updates/ of this server, and for old systems, which cannot do today's HTTPS, over
// plain HTTP and gopher on ports of their own. Off unless --updates names the folder.
//
// Anyone who can reach it may read it, without a token. What protects an update is the publisher's signature, which
// every agent checks. Nothing is written, listed or run here; what fills the folder is Repository.
class UpdateFolder
{
public:
    struct Options
    {
        std::string folder; // "" = off
        std::string bind;  // for the two ports below and the old clients' (OldClients.h); "" = the server's own address
        int httpPort = -1; // plain HTTP; -1 = none, 0 = any free port
        int gopherPort = -1;                          // the same
        static std::string problem(const Options& o); // "" when they go together
    };

    static constexpr std::string_view kPlace = "/updates/";

    // `http`: the main server's address
    bool start(const Options& o, const updraft::http::HttpServer::Options& http, std::string* err);

    void stop()
    {
        m_gopher.reset();
        m_http.reset();
        m_root.clear();
    }

    // A request to the server's own port that is for a file here; false when it is not, or this is off.
    bool serve(const updraft::http::ResponderPtr& s, const updraft::http::Request& r) const;

    bool on() const { return !m_root.empty(); }

    std::string bind() const { return m_bind; }

    std::uint16_t httpPort() const { return m_http ? m_http->port() : 0; } // 0 = not there

    std::uint16_t gopherPort() const { return m_gopher ? m_gopher->port() : 0; }

    // The file at "/updates/...", nullopt for anything that is not an update's: policies and their signatures, and what
    // lies in releases/<product>/<tag>/, and the icons of the catalogue. Never a key, a hidden file, or one outside the
    // folder.
    std::optional<std::string> find(std::string_view place) const;
    // The folder's trust file, its signature and the chain of roots, {"file", "signature"[, "roots"]}, for an agent
    // that last saw Trust::seenAs(); null when there is nothing new. Agents check it.
    updraft::base::Json trustAfter(std::string_view seen) const;

    std::string trustMark() const; // Trust::seenAs() of what is there now; "" without one

    static bool plainName(
        std::string_view name); // of a file or folder that can be handed out: visible, and the same on every system
    static bool isAsset(std::string_view name); // one that may lie in a release

private:
    struct TrustFiles
    {
        std::string json;
        std::string sig;
        std::string roots;
    };

    std::optional<TrustFiles> trustFiles() const;
    static bool isUpdate(const std::vector<std::string>& parts);

    // the folder without links; "" = off
    std::string m_root;
    std::string m_bind;
    std::unique_ptr<updraft::http::HttpServer> m_http;
    std::unique_ptr<updraft::gopher::GopherServer> m_gopher;
};

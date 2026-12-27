// +--------------------------------------------------------------------------------------------------+
// | File:        Url.h                                                                               |
// | Description: An absolute URL (RFC 3986) parsed strictly: ASCII only, valid percent escapes, no   |
// |              spaces or control characters.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// An absolute URL (RFC 3986) parsed strictly: ASCII only, valid percent escapes, no spaces or control characters.
// Scheme and host are lower-cased; toString() writes the URL back with them so.
class UPDRAFT_BASE_EXPORT Url
{
public:
    static std::optional<Url> parse(std::string_view text);
    // %XX escapes turned into their bytes; a '%' not followed by two hex digits stays as it is, and '+' stays '+'.
    static std::string percentDecode(std::string_view text);
    // Every byte but the unreserved characters (letters, digits, "-._~") and, when `keepSlash`, '/' as %XX: safe in a
    // path segment or a query value.
    static std::string percentEncode(std::string_view text, bool keepSlash = false);
    // A reference (absolute, "//host/x", "/x", "x", "?q", "../x") against `base` (RFC 3986 section 5.2), then parsed
    // as strictly as parse(); nullopt when the result is not a valid URL.
    static std::optional<Url> resolve(const Url& base, std::string_view reference);
    // RFC 3986 section 5.2.4: "." and ".." segments taken out of a path.
    static std::string removeDotSegments(std::string_view path);
    // Same scheme, host and effective port (80 for http, 443 for https, else the explicit one).
    static bool sameOrigin(const Url& a, const Url& b);
    // A web address that somebody else named, for a command that a person pastes into a shell: as it is, or "" when any
    // character of it could mean something there, also between quotes.
    static std::string forCommand(std::string_view text);

    std::string toString() const;
    int effectivePort() const; // the explicit port, else 80 / 443, else -1

    const std::string& scheme() const { return m_scheme; }

    const std::string& host() const { return m_host; } // "[::1]" keeps its brackets

    const std::string& userInfo() const { return m_userInfo; }

    int port() const { return m_port; } // -1 when absent

    const std::string& path() const { return m_path; }

    bool hasAuthority() const { return m_hasAuthority; } // "scheme://..."

    bool hasQuery() const { return m_hasQuery; }

    bool hasFragment() const { return m_hasFragment; }

    const std::string& query() const { return m_query; } // without '?', still encoded

    const std::string& fragment() const { return m_fragment; } // without '#', still encoded

private:
    std::string authority() const;
    std::string m_scheme;
    std::string m_host;
    std::string m_userInfo;
    std::string m_path;
    std::string m_query;
    std::string m_fragment;
    int m_port = -1;
    bool m_hasAuthority = false;
    bool m_hasQuery = false;
    bool m_hasFragment = false;
};

} // namespace updraft::base

#pragma once
#include "updraft/base/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::base {

// An absolute URL (RFC 3986) parsed strictly: ASCII only, valid percent escapes, no spaces or control characters.
// Scheme and host are lower-cased. Only what Updraft checks is kept; the original text is not rebuilt.
class UPDRAFT_BASE_EXPORT Url {
public:
    static std::optional<Url> parse(std::string_view text);
    // %XX escapes turned into their bytes; a '%' not followed by two hex digits stays as it is, and '+' stays '+'.
    static std::string percentDecode(std::string_view text);

    const std::string &scheme() const { return m_scheme; }
    const std::string &host() const { return m_host; }      // "[::1]" keeps its brackets
    const std::string &userInfo() const { return m_userInfo; }
    int port() const { return m_port; }                       // -1 when absent
    const std::string &path() const { return m_path; }
    bool hasQuery() const { return m_hasQuery; }
    bool hasFragment() const { return m_hasFragment; }

private:
    std::string m_scheme, m_host, m_userInfo, m_path;
    int m_port = -1;
    bool m_hasQuery = false, m_hasFragment = false;
};

} // namespace updraft::base

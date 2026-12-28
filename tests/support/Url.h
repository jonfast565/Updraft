// +--------------------------------------------------------------------------------------------------+
// | File:        Url.h                                                                               |
// | Description: Takes apart and builds addresses through an interface like QUrl.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Redirect.h"
#include "updraft/base/Url.h"

#include <optional>
#include <ostream>
#include <string>
#include <string_view>

// A URL for the suites with QUrl's member names, on base::Url. It keeps the text it was given: isValid() says whether
// base::Url parses it, and the parts come from that parse. Paths and file names are decoded, as QUrl gives them;
// toString() and toEncoded() are the encoded form.

namespace updraft::test
{

class Url
{
public:
    enum ParsingMode
    {
        TolerantMode,
        StrictMode,
        DecodedMode
    };

    enum FormattingOption
    {
        None = 0,
        FullyEncoded = 0x100000,
        RemoveFilename = 0x800,
        StripTrailingSlash = 0x400
    };

    Url() = default;

    Url(std::string text, int = TolerantMode)
        : m_text(std::move(text)),
          m_url(base::Url::parse(m_text))
    {}

    Url(const char* text, int mode = TolerantMode)
        : Url(std::string(text), mode)
    {}

    static Url fromEncoded(std::string_view text, int = TolerantMode) { return Url(std::string(text)); }

    static Url fromLocalFile(std::string_view path)
    {
        const std::string text = (path.empty() || path.front() == '/') ? std::string(path) : "/" + std::string(path);

        return Url("file://" + base::Url::percentEncode(text, true));
    }

    static std::string fromPercentEncoding(std::string_view text) { return base::Url::percentDecode(text); }

    static std::string toPercentEncoding(std::string_view text) { return base::Url::percentEncode(text); }

    bool isValid() const { return m_url.has_value(); }

    bool isEmpty() const { return m_text.empty(); }

    bool isLocalFile() const { return scheme() == "file"; }

    bool isRelative() const { return !m_url; }

    std::string scheme() const { return m_url ? m_url->scheme() : std::string(); }

    std::string host() const { return m_url ? m_url->host() : std::string(); }

    int port(int otherwise = -1) const { return m_url && m_url->port() >= 0 ? m_url->port() : otherwise; }

    std::string path() const
    {
        return m_url ? base::Url::percentDecode(m_url->path()) : base::Url::percentDecode(m_text);
    }

    std::string query() const { return m_url ? m_url->query() : std::string(); }

    std::string userInfo() const { return m_url ? m_url->userInfo() : std::string(); }

    std::string fileName() const
    {
        const std::string text = path();

        return text.substr(text.rfind('/') + 1);
    }

    std::string toLocalFile() const { return isLocalFile() ? path() : std::string(); }

    std::string toString(int = None) const { return m_url ? m_url->toString() : m_text; }

    std::string toEncoded(int options = None) const { return toString(options); }

    std::string url(int options = None) const { return toString(options); }

    Url resolved(const Url& reference) const
    {
        if (!m_url)
        {
            return reference;
        }

        const auto currentResolved = base::Url::resolve(*m_url, reference.m_text);

        return currentResolved ? Url(currentResolved->toString()) : Url();
    }

    void setPath(std::string_view decoded) { rebuild(base::Url::percentEncode(decoded, true), query(), true); }

    // QUrl-taking forms of base's origin and redirect rules (libs/core's net:: functions).
    static bool sameOrigin(const Url& a, const Url& b)
    {
        return a.m_url && b.m_url && base::Url::sameOrigin(*a.m_url, *b.m_url);
    }

    static base::Redirect::Decision checkRedirect(const Url& origin, const Url& from, std::string_view location)
    {
        return base::Redirect::check(origin.toString(), from.toString(), location);
    }

    void setHost(std::string_view host)
    {
        if (!m_url || !m_url->hasAuthority())
        {
            return;
        }

        std::string text =
            m_url->scheme() + "://" + (m_url->userInfo().empty() ? "" : m_url->userInfo() + "@") + std::string(host);

        if (m_url->port() >= 0)
        {
            text += ":" + std::to_string(m_url->port());
        }

        text += m_url->path() + (m_url->query().empty() ? "" : "?" + m_url->query());

        if (m_url->hasFragment())
        {
            text += "#" + m_url->fragment();
        }

        *this = Url(text);
    }

    void setQuery(std::string_view encoded)
    {
        rebuild(m_url ? m_url->path() : std::string(), std::string(encoded), !encoded.empty());
    }

    friend bool operator==(const Url& a, const Url& b) { return a.toString() == b.toString(); }

    friend bool operator!=(const Url& a, const Url& b) { return !(a == b); }

    friend bool operator<(const Url& a, const Url& b) { return a.toString() < b.toString(); }

    friend std::ostream& operator<<(std::ostream& os, const Url& u) { return os << u.toString(); }

private:
    void rebuild(const std::string& path, const std::string& query, bool withQuery)
    {
        if (!m_url)
        {
            *this = Url(path + (withQuery ? "?" + query : std::string()));

            return;
        }

        std::string head = m_url->scheme() + ":";

        if (m_url->hasAuthority())
        {
            head += "//";

            if (!m_url->userInfo().empty())
            {
                head += m_url->userInfo() + "@";
            }

            head += m_url->host();

            if (m_url->port() >= 0)
            {
                head += ":" + std::to_string(m_url->port());
            }
        }

        std::string text = head + path + (withQuery && !query.empty() ? "?" + query : std::string());

        if (m_url->hasFragment())
        {
            text += "#" + m_url->fragment();
        }

        *this = Url(text);
    }

    std::string m_text;
    std::optional<base::Url> m_url;
};

} // namespace updraft::test

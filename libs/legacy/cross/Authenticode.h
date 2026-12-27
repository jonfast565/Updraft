// +--------------------------------------------------------------------------------------------------+
// | File:        Authenticode.h                                                                      |
// | Description: Who signed a Windows program, on a system that cannot say: the whole file is under  |
// |              the signature, its certificate is made for signing programs and comes from an       |
// |              authority in roots.pem or signers.pem (the owner's own list) in the client's        |
// |              folder, none of the certificates was revoked (asked online), and a time stamp       |
// |              counts where the certificate has run out since.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cms.h"
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::legacy
{

// Who signed a Windows program, on a system that cannot say: the whole file is under the signature, its certificate is
// made for signing programs and comes from an authority in roots.pem or signers.pem (the owner's own list) in the
// client's folder, none of the certificates was revoked (asked online), and a time stamp counts where the certificate
// has run out since. Stricter than Windows: SHA-1 signatures and data hidden behind the signature are refused.
class Authenticode
{
public:
    Authenticode(Host& host, std::string folder)
        : m_host(host),
          m_folder(std::move(folder))
    {}

    // "" = `subject`, the common name or the whole subject as Windows writes it, signed the file. Else why not.
    std::string problem(const std::string& file, const std::string& subject);

private:
    struct Layout
    {
        std::uint32_t checksum = 0;
        std::uint32_t entry = 0;
        std::uint32_t table = 0;
    }; // where in the file

    static std::uint32_t number(std::string_view s, std::size_t at, int bytes);

    std::string layout(const std::string& file, Layout* at, std::string* table);
    std::string digest(const std::string& file, const Layout& at, mbedtls_md_type_t with);
    bool walk(const std::string& file, const std::function<void(std::uint32_t, std::string_view)>& each);
    std::string judge(const Cms& cms, const std::string& file, const Layout& at, const std::string& subject);
    static std::optional<Cms> strongest(const Cms& first); // old and new signatures can be in one file

    Host& m_host;
    std::string m_folder;
};

} // namespace updraft::legacy

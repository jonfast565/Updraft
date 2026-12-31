// +--------------------------------------------------------------------------------------------------+
// | File:        MachineVouch.h                                                                      |
// | Description: A person's word that a key is a certain machine's, and what that machine is called  |
// |              (right `enroll`).                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Certificate.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::certs
{

// A person's word that a key is a certain machine's, and what that machine is called (right `enroll`). It carries that
// person's certificate, so it goes on counting when the certificate has ended: the root issued it, and it was good on
// the day. It ends when the account may not vouch any more.
//
//   {"format": 1, "statement": "<base64 of {"machine", "key", "name", "made"}>", "certificate": "<base64 DER>",
//   "signatures": [...]}      (kind `vouch`)
class UPDRAFT_CERTS_EXPORT MachineVouch
{
public:
    static constexpr std::size_t kMaxBytes = 8192;

    // `key`: the machine's, 32 raw bytes. `name`: a MachineName::plain, "" = it told none. "" when `secretKey` is not
    // that certificate's.
    static std::string make(const std::string& machine, std::string_view key, const std::string& name,
                            const Certificate& mine, std::string_view secretKey, base::TimePoint now);
    static std::optional<MachineVouch> parse(std::string_view text, std::string* why);

    const std::string& machine() const { return m_machine; }

    const std::string& key() const { return m_key; }

    const std::string& name() const { return m_name; }

    const std::string& by() const { return m_certificate.name(); } // the account's id

    // Why it does not count, "" = it does. `roots`: every root this fleet has had.
    std::string problem(const Trust& trust, const std::vector<Certificate>& roots) const;

private:
    explicit MachineVouch(Certificate c)
        : m_certificate(std::move(c))
    {}

    Certificate m_certificate;
    std::string m_statement;
    std::string m_machine;
    std::string m_key;
    std::string m_name;
    base::TimePoint m_made{};
};

} // namespace updraft::certs

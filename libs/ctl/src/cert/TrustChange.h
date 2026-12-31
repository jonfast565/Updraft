// +--------------------------------------------------------------------------------------------------+
// | File:        TrustChange.h                                                                       |
// | Description: What the verbs share that change the trust file: they read it, change it with the   |
// |              root's key, and write or send it.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"
#include "updraft/certs/Issuer.h"
#include "updraft/certs/Renewal.h"
#include "updraft/certs/TrustEditor.h"

#include <optional>
#include <string>
#include <vector>

// What the verbs share that change the trust file: they read it, change it with the root's key, and write or send it.
class TrustChange : public CertVerb
{
public:
    using CertVerb::CertVerb;

protected:
    std::vector<std::string> rights(std::string* why) const; // of --may
    // A file, or the account of one that waits at the place this works with.
    std::optional<updraft::certs::Renewal> readRequest(const std::string& what, std::string* why) const;
    std::string
    unproven(const updraft::certs::Renewal& request) const; // "", or why nobody can know yet whose key it is
    static std::optional<updraft::certs::Issuer> issuer(const std::string& certificate, const std::string& key,
                                                        std::string* why);
    std::optional<updraft::certs::TrustEditor> editor(std::string* why) const; // of m_from
    int save(updraft::certs::TrustEditor& e, const std::string& said,
             const std::string& roots = {}) const; // roots: "" = as they were

    mutable updraft::certs::RenewalRound m_from; // what editor() found

private:
    std::vector<std::string> commandRights() const; // for every command such an account may approve
};

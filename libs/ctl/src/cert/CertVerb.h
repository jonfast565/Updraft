// +--------------------------------------------------------------------------------------------------+
// | File:        CertVerb.h                                                                          |
// | Description: One verb of updraftctl cert.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TrustPlace.h"
#include "updraft/base/CommandLine.h"
#include "updraft/certs/Issuer.h"
#include "updraft/model/Account.h"

#include <optional>
#include <ostream>
#include <string>

// One verb of updraftctl cert. A new one is a class of its own and a line in CertCommand::verbs().
class CertVerb
{
public:
    static constexpr int kOk = 0;
    static constexpr int kFail = 1;
    static constexpr int kUsage = 2;

    struct World
    {
        std::ostream& out;
        std::ostream& err;
    };

    CertVerb(const updraft::base::CommandLine& p, const World& w)
        : m_p(p),
          m_w(w),
          m_place(p)
    {}

    CertVerb(const CertVerb&) = delete;
    CertVerb& operator=(const CertVerb&) = delete;
    virtual ~CertVerb() = default;

    virtual int run() const = 0; // the exit code

    static const char* usage();
    static std::string day(updraft::base::TimePoint t);

protected:
    static constexpr int kDays = 90;
    static constexpr int kRootDays = 3650;

    std::string word(std::size_t i) const { return m_p.positional().size() > i ? m_p.positional()[i] : std::string(); }

    int fail(const std::string& why) const;
    int bad(const std::string& why) const;
    std::optional<updraft::certs::Issuer::Validity> validity(int days, std::string* why) const;
    static int daysOf(updraft::Account::Kind k);
    static int daysOf(const updraft::Account& a);
    static std::string atTheLatest(const updraft::Account* a);

    const updraft::base::CommandLine& m_p;
    const World& m_w;
    TrustPlace m_place;
};

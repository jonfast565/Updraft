// +--------------------------------------------------------------------------------------------------+
// | File:        CertCommand.h                                                                       |
// | Description: updraftctl cert ...: the certificates of a fleet and its trust file (kText has the  |
// |              list).                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TrustPlace.h"
#include "updraft/base/CommandLine.h"
#include "updraft/certs/RenewalRound.h"

#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <vector>

// updraftctl cert ...: the certificates of a fleet and its trust file (kText has the list). What changes the trust file
// is done where the root's private key is.
class CertCommand
{
public:
    struct World
    {
        std::ostream& out;
        std::ostream& err;
    };

    static int run(const std::vector<std::string>& args);
    static int run(const std::vector<std::string>& args, const World& world);
    static int trust(const std::vector<std::string>& args,
                     const World& world); // updraftctl fleet trust [ROOT.pem] [--server URL]

private:
    using Verb = int (CertCommand::*)() const;

    static updraft::base::CommandLine options();
    static const std::map<std::string, Verb>& verbs();
    static int daysOf(updraft::Account::Kind k);
    static int daysOf(const updraft::Account& a);
    static std::string atTheLatest(const updraft::Account* a);

    CertCommand(const updraft::base::CommandLine& p, const World& w)
        : m_p(p),
          m_w(w),
          m_place(p)
    {}

    int root() const;
    int request() const;
    int issue() const;
    int status() const;
    int renew() const;
    int renewOne() const;
    int replace() const;
    int changeRoot() const;
    int mode() const;
    int publish() const;
    int drop() const;
    int revoke() const;
    int allow() const;
    int twoPeople() const;
    int show() const;

    std::string word(std::size_t i) const { return m_p.positional().size() > i ? m_p.positional()[i] : std::string(); }

    int fail(const std::string& why) const;
    int bad(const std::string& why) const;
    std::vector<std::string> rights(std::string* why) const;
    std::vector<std::string> commandRights() const; // for every command such an account may approve
    std::optional<updraft::certs::Renewal> readRequest(std::string* why) const;
    std::string
    unproven(const updraft::certs::Renewal& request) const; // "", or why nobody can know yet whose key it is
    std::optional<updraft::certs::Issuer::Validity> validity(int days, std::string* why) const;
    std::optional<std::string> ownKey(std::string* why) const;
    std::optional<updraft::certs::Issuer> issuer(const std::string& certificate, const std::string& key,
                                                 std::string* why) const;
    std::optional<updraft::certs::TrustEditor> editor(std::string* why) const; // of m_from
    int save(updraft::certs::TrustEditor& e, const std::string& said,
             const std::string& roots = {}) const; // roots: "" = as they were
    static void print(const updraft::TrustFile& f, std::ostream& out);
    void printReach(std::int64_t serial) const;
    void printWaiting(const std::vector<updraft::certs::Renewal>& requests, const updraft::TrustFile& file) const;

    const updraft::base::CommandLine& m_p;
    const World& m_w;
    TrustPlace m_place;
    mutable updraft::certs::RenewalRound m_from; // what editor() found
};

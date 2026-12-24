#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/certs/TrustEditor.h"

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

// updraftctl cert root|request|issue|renew|drop|revoke|allow|two-people|show: the certificates of a fleet and its trust file. Everything
// but `request` and `show` is done where the root's private key is.
class CertCommand {
public:
    struct World { std::ostream &out, &err; };
    static int run(const std::vector<std::string> &args);
    static int run(const std::vector<std::string> &args, const World &world);
    static int trust(const std::vector<std::string> &args, const World &world);   // updraftctl fleet trust [ROOT.pem] [--server URL]

private:
    CertCommand(const updraft::base::CommandLine &p, const World &w) : m_p(p), m_w(w) {}
    int root() const;
    int request() const;
    int issue() const;
    int renew() const;
    int drop() const;
    int revoke() const;
    int allow() const;
    int twoPeople() const;
    int show() const;

    std::string word(std::size_t i) const { return m_p.positional().size() > i ? m_p.positional()[i] : std::string(); }
    int fail(const std::string &why) const;
    int bad(const std::string &why) const;
    std::vector<std::string> rights(std::string *why) const;
    std::optional<updraft::certs::Request> readRequest(std::string *why) const;
    std::optional<updraft::certs::Issuer::Validity> validity(int days, std::string *why) const;
    std::optional<std::string> ownKey(std::string *why) const;
    std::optional<updraft::certs::TrustEditor> editor(std::string *why) const;
    int save(updraft::certs::TrustEditor &e, const std::string &said) const;
    static void print(const updraft::TrustFile &f, std::ostream &out);

    const updraft::base::CommandLine &m_p;
    const World &m_w;
};

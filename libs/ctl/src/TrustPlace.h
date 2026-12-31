// +--------------------------------------------------------------------------------------------------+
// | File:        TrustPlace.h                                                                        |
// | Description: Where `updraftctl cert` finds a fleet's trust file and puts the next one: --server  |
// |              URL a fleet server, which also has the requests that wait --round FILE --out FILE   |
// |              the same, carried to the computer with the root and back (cert status --out, cert   |
// |              publish) --trust FILE a file, its signature and roots.json beside it                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/certs/RenewalRound.h"

#include <optional>
#include <string>

// Where `updraftctl cert` finds a fleet's trust file and puts the next one:
//   --server URL              a fleet server, which also has the requests that wait
//   --round FILE --out FILE   the same, carried to the computer with the root and back (cert status --out, cert
//   publish)
//   --trust FILE              a file, its signature and roots.json beside it
class TrustPlace
{
public:
    explicit TrustPlace(const updraft::base::CommandLine& p)
        : m_p(p)
    {}

    static void add(updraft::base::CommandLine* p);

    bool onServer() const { return m_p.isSet("server"); }

    std::optional<updraft::certs::RenewalRound> read(std::string* why) const;
    // `roots`: what roots.json has to say now. "" or why not; *said: what a person does next.
    std::string write(const updraft::certs::RenewalRound& from, const updraft::certs::TrustEditor::Signed& next,
                      const std::string& roots, std::string* said) const;
    std::string send(const updraft::base::Json& answer) const;           // --server; "" or why not
    std::optional<updraft::base::Json> machines(std::string* why) const; // --server: the fleet's, as it lists them
    std::string leave(const std::string& request) const;                 // the same for a request of one's own

private:
    std::optional<updraft::base::Json> ask(const std::string& method, const std::string& path, const std::string& body,
                                           std::string* why) const;
    std::string writeFiles(const updraft::certs::TrustEditor::Signed& next, const std::string& roots) const;

    const updraft::base::CommandLine& m_p;
};

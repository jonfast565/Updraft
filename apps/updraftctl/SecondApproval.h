// +--------------------------------------------------------------------------------------------------+
// | File:        SecondApproval.h                                                                    |
// | Description: updraftctl fleet pending|approve|deny, and the first half of `push --two-people`:   |
// |              commands that two people approve.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandReview.h"

#include <functional>
#include <optional>
#include <string>

// updraftctl fleet pending|approve|deny, and the first half of `push --two-people`: commands that two people approve.
class SecondApproval
{
public:
    // One call of the server's admin API; nullopt (and *error) when it fails.
    using Call = std::function<std::optional<updraft::base::Json>(const std::string& method, const std::string& path,
                                                                  const std::string& body, std::string* error)>;

    struct Options
    {
        std::string id;       // the command (approve as the second, deny)
        std::string keyFile;  // the approval key (fleet approve)
        updraft::Trust trust; // who may approve what
        bool yes = false;     // do not ask
        bool json = false;
    };

    SecondApproval(Call call, Options o)
        : m_call(std::move(call)),
          m_opt(std::move(o))
    {}

    int pending() const;
    int approve() const;
    int deny() const;

    // Why machines would not take this push ("" = they would).
    static std::string pushProblem(const updraft::Trust& trust, updraft::fleet::CommandAction action,
                                   const std::string& secretKey, bool needsTwo, bool longer = false);
    // Approves `c` first and leaves it waiting on the server.
    static int pushFirst(const Call& call, const updraft::fleet::Command& c, const std::string& secretKey, bool dryRun);
    static std::int64_t highestWaitingSerial(const updraft::base::Json& answer,
                                             const std::string& account); // in GET /admin/pending

private:
    static int fail(const std::string& why);

    std::optional<std::vector<updraft::fleet::CommandReview>> waiting(std::string* error,
                                                                      updraft::base::Json* raw = nullptr) const;
    static void print(const updraft::fleet::CommandReview& r);
    bool openScript(updraft::fleet::CommandReview* r, std::string* why) const;
    bool confirmed(const std::string& question) const;

    Call m_call;
    Options m_opt;
};

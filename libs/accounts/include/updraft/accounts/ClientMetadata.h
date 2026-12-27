// +--------------------------------------------------------------------------------------------------+
// | File:        ClientMetadata.h                                                                    |
// | Description: What a program that asks for access says about itself (OAuth Client ID Metadata     |
// |              Document): its client id is the https address of a JSON document at its maker's.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::accounts
{

// What a program that asks for access says about itself (OAuth Client ID Metadata Document): its client id is the https
// address of a JSON document at its maker's. Nobody checked what it says: only the host is known to be true, so that is
// shown beside the name.
class UPDRAFT_ACCOUNTS_EXPORT ClientMetadata
{
public:
    static constexpr std::size_t kMaxBytes = 5 * 1024; // as the draft recommends

    // "claude.ai", "Claude Code"
    std::string id;
    std::string host;
    std::string name;
    std::vector<std::string> redirects; // those an answer may go to
    bool refreshes = false;             // it says that it can use a refresh token

    // "" or why this can't be a client id: https, a host name, a path, and nothing that hides where it leads.
    static std::string idProblem(const std::string& id);
    // The document that `id` led to.
    static std::optional<ClientMetadata> parse(std::string_view json, const std::string& id, std::string* why);

    // Whether an answer may go to that address. It has to be one of the document's, letter by letter; of one on the
    // person's own computer (127.0.0.1, [::1], localhost) the port may differ, as RFC 8252 has it: such a program takes
    // a free one each time.
    bool goesBackTo(const std::string& redirect) const;
    bool onlyLocal() const; // any program on the person's computer can say to be this one
    static bool isLocal(const std::string& redirect);
    static bool redirectOk(const std::string& redirect); // https, or http on the person's own computer

private:
    static bool localHost(const base::Url& u);
    static bool named(const base::Json& list, std::string_view v);
};

} // namespace updraft::accounts

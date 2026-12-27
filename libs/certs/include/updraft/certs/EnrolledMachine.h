// +--------------------------------------------------------------------------------------------------+
// | File:        EnrolledMachine.h                                                                   |
// | Description: One machine of the server's list, and what a console may believe about it.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/certs/Certificate.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::certs
{

// One machine of the server's list, and what a console may believe about it. The server's own word counts for nothing
// here.
class UPDRAFT_CERTS_EXPORT EnrolledMachine
{
public:
    enum class Standing
    {
        Vouched, // by somebody who may
        Fits,    // it joined with a code of the person asking: they can vouch without looking further
        Open,    // nobody has yet: another one made the code, or the fingerprint has to be compared
        Broken,  // its key does not follow from the one somebody vouched for
    };
    // `mine`: the secret keys of the person asking, old ones too. nullopt for an entry that makes no sense.
    static std::optional<EnrolledMachine> read(const base::Json& entry, const Trust& trust,
                                               const std::vector<Certificate>& roots,
                                               const std::vector<std::string>& mine);

    // key: 32 raw bytes; by: the account that vouched, byName: as people call it; access: open, shut, copied, again
    std::string machine;
    std::string key;
    std::string access;
    std::string by;
    std::string byName;
    std::string enrolled;
    std::string name; // what it was called when somebody vouched for it, "" = nothing
    std::vector<std::string>
        keys;          // `key` and those before it, for what it signed earlier; empty when it can't be believed
    std::string note;  // why an earlier vouch does not count any more
    std::string asked; // when another key wanted to join as this machine, "" = never
    Standing standing = Standing::Open;

    bool believed() const
    {
        return standing == Standing::Vouched || standing == Standing::Fits;
    } // this key is this machine's

    // Whether a person said that this is its name. `reported`: MachineName::reported; without a name it is shown by its
    // id, which needs nobody's word.
    bool called(const std::string& reported) const
    {
        return reported.empty() || (standing == Standing::Vouched && name == reported);
    }
};

} // namespace updraft::certs

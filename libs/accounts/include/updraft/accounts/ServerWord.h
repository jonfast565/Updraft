// +--------------------------------------------------------------------------------------------------+
// | File:        ServerWord.h                                                                        |
// | Description: What may be believed of each answer of a fleet server, which can be stolen, and who |
// |              checks its proof.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// What the console and updraftctl may believe of what a fleet server answers. A server can be stolen, so an answer is
// either proven by a signature that its reader checks, or it is only shown, and then nothing is approved because of it
// that a person has not read.
#include "updraft/accounts/Export.h"

#include <span>
#include <string_view>

namespace updraft::accounts
{

class UPDRAFT_ACCOUNTS_EXPORT ServerWord
{
public:
    enum class Proof
    {
        Approved, // the approval of a person, the root or an account the trust file names is checked over the bytes
        Machine,  // the machine's own key proves it, checked here
        Vouched,  // a person's vouch is checked for what matters in it: the machine's key and its name
        Shown,    // the server's word, and shown as that
        Receipt   // what became of a request. A false one hides that nothing happened; nothing builds on it
    };

    struct Line
    {
        // as in EndpointTable
        std::string_view method;
        std::string_view pattern;
        Proof proof;
        std::string_view guard; // who checks it; or what keeps a lie in it from being approved by somebody
    };

    static std::span<const Line> all(); // one for each line of EndpointTable (a test checks)
    static std::span<const Line>
    others(); // what the server says elsewhere: the public update files and the live channel
    static const Line* find(std::string_view method, std::string_view pattern);
};

} // namespace updraft::accounts

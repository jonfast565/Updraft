#include "updraft/accounts/ServerWord.h"

namespace updraft::accounts
{

std::span<const ServerWord::Line> ServerWord::others()
{
    static constexpr Line lines[] =
    {
        {
            "GET",
            "/updates/trust.json",
            Proof::Approved,
            "Trust::take: the root's, and never an older one"
        },
        {
            "GET",
            "/updates/roots.json",
            Proof::Approved,
            "RootChain: each root by the one before it"
        },
        {
            "GET",
            "/updates/channels.json",
            Proof::Approved,
            "Trust::vouched; with --server the server approves what comes of it, not the person"
        },
        {
            "GET",
            "/updates/catalog.json",
            Proof::Approved,
            "Trust::vouched, and each grant by the person who made it"
        },
        {
            "GET",
            "/updates/*",
            Proof::Approved,
            "packages: the release approval, by whoever installs them"
        },
        {
            "GET",
            "the live channel",
            Proof::Shown,
            "hints that something may be new; whoever gets one asks again"
        },
    };

    return lines;
}

} // namespace updraft::accounts

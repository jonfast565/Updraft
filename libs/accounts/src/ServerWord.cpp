#include "updraft/accounts/ServerWord.h"

#include <algorithm>

namespace updraft::accounts {

namespace {

constexpr std::string_view kLook = "to look at; no command, policy or certificate is made from it unread",
                           kReadFirst = "the person reads all of it, and what they read is what they approve: no --yes, and nothing that changed since",
                           kNames = "names and states; JoinDesk::doubts and Recipients say which names nobody vouched for, before anything goes there",
                           kSession = "worth something on this server only; machines ask for a person's key",
                           kDone = "whether it was taken; machines decide by themselves what they accept";

} // namespace

std::span<const ServerWord::Line> ServerWord::all()
{
    static constexpr Line lines[] = {
        {"GET", "/admin/sign-in", Proof::Shown, "how to sign in here; SignIn opens only safe addresses that ask for this very sign-in"},
        {"POST", "/admin/session", Proof::Receipt, kSession},
        {"POST", "/admin/session/code", Proof::Receipt, kSession},
        {"POST", "/admin/session/sso/start", Proof::Shown, "SignIn::safeToOpen and asksForOurs, before a browser opens it"},
        {"POST", "/admin/session/sso/finish", Proof::Receipt, kSession},
        {"POST", "/admin/session/renew", Proof::Receipt, kSession},
        {"DELETE", "/admin/session", Proof::Receipt, kSession},
        {"GET", "/admin/session", Proof::Shown, "who the server thinks is signed in: it decides which buttons show, not what machines accept"},
        {"POST", "/admin/session/password", Proof::Receipt, kSession},
        {"POST", "/admin/session/confirm", Proof::Receipt, kSession},
        {"POST", "/admin/session/two-factor", Proof::Shown, "a secret for this one account on this one server"},
        {"POST", "/admin/session/two-factor/confirm", Proof::Receipt, kSession},
        {"POST", "/admin/session/two-factor/remove", Proof::Receipt, kSession},
        {"POST", "/admin/session/two-factor/recovery-codes", Proof::Receipt, kSession},
        {"PUT", "/admin/session/operator-key", Proof::Receipt, kSession},
        {"GET", "/admin/session/all", Proof::Shown, kLook},
        {"DELETE", "/admin/session/all/*", Proof::Receipt, kSession},
        {"GET", "/admin/access-keys", Proof::Shown, kLook},
        {"POST", "/admin/access-keys", Proof::Receipt, kDone},
        {"DELETE", "/admin/access-keys/*", Proof::Receipt, kDone},
        {"GET", "/admin/fleet", Proof::Shown, "counts, for a warning before a rollout goes on; the version is named in the question"},
        {"GET", "/admin/trust", Proof::Approved, "KnownFleet and TrustOption: the root's, and never an older one than was seen"},
        {"GET", "/admin/signer", Proof::Shown, "what the server says of its own account; what that may do is in the trust file, and its request is proven (GET /admin/requests)"},
        {"GET", "/admin/enrolment", Proof::Vouched, "MachineDesk::read and EnrolledMachine: a key or a name that nobody vouched for is said to be one"},
        {"POST", "/admin/enrolment/codes", Proof::Receipt, kDone},
        {"DELETE", "/admin/enrolment/codes/*", Proof::Receipt, kDone},
        {"POST", "/admin/machines/*/vouch", Proof::Receipt, kDone},
        {"POST", "/admin/machines/*/access", Proof::Receipt, kDone},
        {"GET", "/admin/requests", Proof::Machine, "Renewal::provenBy: proven by the key it replaces; one without that proof takes its fingerprint, as its owner reads it out (certs::ReadOut)"},
        {"POST", "/admin/requests", Proof::Receipt, kDone},
        {"DELETE", "/admin/requests/*", Proof::Receipt, kDone},
        {"POST", "/admin/signer", Proof::Receipt, kDone},
        {"GET", "/admin/automation", Proof::Shown, kLook},
        {"POST", "/admin/automation/run", Proof::Receipt, kDone},
        {"GET", "/admin/automation/runs/*/output", Proof::Machine, "PageReader: what the server opened itself is marked as that"},
        {"POST", "/admin/automation/stop", Proof::Receipt, kDone},
        {"POST", "/admin/automation/resume", Proof::Receipt, kDone},
        {"POST", "/admin/automation/replace", Proof::Receipt, kDone},
        {"POST", "/admin/policy", Proof::Receipt, kDone},
        {"POST", "/admin/catalog", Proof::Receipt, kDone},
        {"POST", "/admin/trust", Proof::Receipt, kDone},
        {"GET", "/admin/releases", Proof::Shown, kLook},
        {"DELETE", "/admin/releases/*/*", Proof::Receipt, kDone},
        {"POST", "/admin/uploads", Proof::Receipt, kDone},
        {"PUT", "/admin/uploads/*/*", Proof::Receipt, kDone},
        {"DELETE", "/admin/uploads/*", Proof::Receipt, kDone},
        {"POST", "/admin/icons", Proof::Receipt, kDone},
        {"GET", "/admin/machine-settings", Proof::Shown, kLook},
        {"PUT", "/admin/machine-settings", Proof::Receipt, kDone},
        {"GET", "/admin/machine-settings/machines/*", Proof::Shown, kLook},
        {"GET", "/admin/machine-settings/states", Proof::Shown, kLook},
        {"GET", "/admin/machine-settings/waiting", Proof::Shown, kReadFirst},
        {"POST", "/admin/machine-settings/signed", Proof::Receipt, kDone},
        {"GET", "/admin/machines", Proof::Shown, kNames},
        {"GET", "/admin/machines/*", Proof::Shown, kLook},
        {"GET", "/admin/machines/*/installs", Proof::Shown, kLook},
        {"GET", "/admin/compliance", Proof::Shown, kLook},
        {"GET", "/admin/compliance/history", Proof::Shown, kLook},
        {"GET", "/admin/changes", Proof::Shown, kLook},
        {"GET", "/admin/live", Proof::Shown, "a WebSocket; see others()"},
        {"POST", "/admin/live", Proof::Shown, "a stream or a poll; see others()"},
        {"GET", "/admin/rules", Proof::Shown, "rules are not approved. A fix from one opens the script editor or the form, where it is read before it goes"},
        {"GET", "/admin/commands", Proof::Shown, "a list; a command that goes again is read from its envelope. A number that is too high makes machines refuse, never accept"},
        {"GET", "/admin/commands/*/machines", Proof::Shown, "outcomes; a retry goes to none but the machines that the command itself named"},
        {"GET", "/admin/commands/*/runs", Proof::Shown, kLook},
        {"GET", "/admin/jobs", Proof::Shown, "which jobs there are; the question names command and machine, and the agent finds its own job by the command"},
        {"GET", "/admin/schedules", Proof::Shown, kLook},
        {"GET", "/admin/commands/*/script", Proof::Shown, "ScriptOrigin says whether this computer knows it as sent, or has only the server's copy"},
        {"GET", "/admin/commands/*/output", Proof::Machine, "PageReader and BundleReader: a script's output and collected files, each piece by the machine's vouched key, its place and the command. What other commands say is clear text, and only the server's word"},
        {"GET", "/admin/commands/*/envelope", Proof::Approved, "SentCommand::read, for the id that was asked for"},
        {"GET", "/admin/machines/*/installs/*/output", Proof::Shown, "a log as the server has it; it is not called the machine's own"},
        {"POST", "/admin/commands", Proof::Receipt, kDone},
        {"PUT", "/admin/rules", Proof::Receipt, kDone},
        {"PUT", "/admin/machines/*/about", Proof::Receipt, kDone},
        {"POST", "/admin/tags", Proof::Receipt, kDone},
        {"GET", "/admin/machine-categories", Proof::Shown, kLook},
        {"PUT", "/admin/machine-categories", Proof::Receipt, kDone},
        {"POST", "/admin/machine-categories/values", Proof::Receipt, kDone},
        {"GET", "/admin/smart-groups", Proof::Shown, kLook},
        {"PUT", "/admin/smart-groups", Proof::Receipt, kDone},
        {"GET", "/admin/alerts", Proof::Shown, kLook},
        {"POST", "/admin/alerts/acknowledge", Proof::Receipt, kDone},
        {"POST", "/admin/alerts/silence", Proof::Receipt, kDone},
        {"GET", "/admin/alerts/settings", Proof::Shown, kLook},
        {"PUT", "/admin/alerts/settings", Proof::Receipt, kDone},
        {"POST", "/admin/alerts/test", Proof::Receipt, kDone},
        {"GET", "/admin/help", Proof::Shown, kLook},
        {"POST", "/admin/help/*", Proof::Receipt, kDone},
        {"DELETE", "/admin/machines/*", Proof::Receipt, kDone},
        {"GET", "/admin/exceptions", Proof::Shown, kLook},
        {"PUT", "/admin/exceptions/*/*", Proof::Receipt, kDone},
        {"DELETE", "/admin/exceptions/*/*", Proof::Receipt, kDone},
        {"GET", "/admin/software-requests", Proof::Shown, kLook},
        {"POST", "/admin/software-requests/*", Proof::Receipt, kDone},
        {"GET", "/admin/assignments", Proof::Shown, kLook},
        {"POST", "/admin/assignments", Proof::Receipt, kDone},
        {"POST", "/admin/assignments/preview", Proof::Shown, "how many it would reach; the server approves assignments, and only within what a person granted"},
        {"GET", "/admin/assignments/*", Proof::Shown, kLook},
        {"DELETE", "/admin/assignments/*", Proof::Receipt, kDone},
        {"POST", "/admin/assignments/*/confirm", Proof::Receipt, kDone},
        {"POST", "/admin/assignments/*/retry", Proof::Receipt, kDone},
        {"GET", "/admin/wake", Proof::Shown, "hardware addresses; the worst a false one does is wake the wrong machine, or none"},
        {"GET", "/admin/rollout", Proof::Shown, "what each ring has; recall and going back name the versions in the question, and a ring of commands its machines; all stop when that has changed since"},
        {"GET", "/admin/audit", Proof::Shown, kLook},
        {"GET", "/admin/pending", Proof::Approved, "CommandReview: the first person's approval is checked, and the second approves the same bytes"},
        {"POST", "/admin/pending", Proof::Receipt, kDone},
        {"POST", "/admin/pending/*/cosign", Proof::Receipt, kDone},
        {"POST", "/admin/pending/*/decline", Proof::Receipt, kDone},
        {"GET", "/admin/drafts", Proof::Shown, kReadFirst},
        {"POST", "/admin/drafts", Proof::Receipt, kDone},
        {"GET", "/admin/drafts/*", Proof::Shown, kLook},
        {"POST", "/admin/drafts/*/decline", Proof::Receipt, kDone},
        {"POST", "/admin/drafts/*/sent", Proof::Receipt, kDone},
        {"GET", "/admin/desk", Proof::Shown, "which sessions run; who sits at the other end is proven by SessionProof"},
        {"POST", "/admin/desk/ticket", Proof::Shown, "a place to meet; SessionProof shows that the machine is there"},
        {"GET", "/admin/accounts", Proof::Shown, kLook},
        {"POST", "/admin/accounts", Proof::Receipt, kDone},
        {"PUT", "/admin/accounts/*", Proof::Receipt, kDone},
        {"POST", "/admin/accounts/*/password", Proof::Receipt, kDone},
        {"POST", "/admin/accounts/*/reset-two-factor", Proof::Receipt, kDone},
        {"POST", "/admin/accounts/*/link", Proof::Receipt, kDone},
        {"GET", "/admin/accounts/*/sessions", Proof::Shown, kLook},
        {"DELETE", "/admin/accounts/*/sessions/*", Proof::Receipt, kDone},
        {"GET", "/admin/settings", Proof::Shown, kLook},
        {"PUT", "/admin/settings", Proof::Receipt, kDone},
    };
    return lines;
}

std::span<const ServerWord::Line> ServerWord::others()
{
    static constexpr Line lines[] = {
        {"GET", "/updates/trust.json", Proof::Approved, "Trust::take: the root's, and never an older one"},
        {"GET", "/updates/roots.json", Proof::Approved, "RootChain: each root by the one before it"},
        {"GET", "/updates/channels.json", Proof::Approved, "Trust::vouched; with --server the server approves what comes of it, not the person"},
        {"GET", "/updates/catalog.json", Proof::Approved, "Trust::vouched, and each grant by the person who made it"},
        {"GET", "/updates/*", Proof::Approved, "packages: the release approval, by whoever installs them"},
        {"GET", "the live channel", Proof::Shown, "hints that something may be new; whoever gets one asks again"},
    };
    return lines;
}

const ServerWord::Line *ServerWord::find(std::string_view method, std::string_view pattern)
{
    const auto lines = all();
    const auto it = std::find_if(lines.begin(), lines.end(), [&](const Line &l) { return l.method == method && l.pattern == pattern; });
    return it == lines.end() ? nullptr : &*it;
}

} // namespace updraft::accounts

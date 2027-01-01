#include "updraft/accounts/EndpointTable.h"

#include "updraft/accounts/Access.h"
#include "updraft/accounts/Endpoint.h"

#include <algorithm>

namespace updraft::accounts
{

namespace
{

using Proof = ServerWord::Proof;

// what keeps a lie in an answer from being approved by somebody, where more than one endpoint says the same
constexpr std::string_view kLook = "to look at; no command, policy or certificate is made from it unread";
constexpr std::string_view kReadFirst =
    "the person reads all of it, and what they read is what they approve: no --yes, and nothing that changed since";
constexpr std::string_view kNames =
    "names and states; JoinDesk::doubts and Recipients say which names nobody vouched for, before anything goes there";
constexpr std::string_view kSession = "worth something on this server only; machines ask for a person's key";
constexpr std::string_view kDone = "whether it was taken; machines decide by themselves what they accept";

} // namespace

const std::vector<Endpoint>& EndpointTable::all()
{
    static const std::vector<Endpoint> table =
    {
        // signing in, and one's own session and account
        {
            "GET",
            "/admin/sign-in",
            Access::Open,
            Proof::Shown,
            "how to sign in here; SignIn opens only safe addresses that ask for this very sign-in"
        },
        {
            "POST",
            "/admin/session",
            Access::Open,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/code",
            Access::Open,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/sso/start",
            Access::Open,
            Proof::Shown,
            "SignIn::safeToOpen and asksForOurs, before a browser opens it"
        },
        {
            "POST",
            "/admin/session/sso/finish",
            Access::Open,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/renew",
            Access::Renewal,
            Proof::Receipt,
            kSession
        },
        {
            "DELETE",
            "/admin/session",
            Access::Renewal,
            Proof::Receipt,
            kSession
        },
        {
            "GET",
            "/admin/session",
            Access::SignedIn,
            Proof::Shown,
            "who the server thinks is signed in: it decides which buttons show, not what machines accept"
        },
        {
            "POST",
            "/admin/session/password",
            Access::OwnAccount,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/confirm",
            Access::OwnAccountFull,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/two-factor",
            Access::OwnAccount,
            Proof::Shown,
            "a secret for this one account on this one server"
        },
        {
            "POST",
            "/admin/session/two-factor/confirm",
            Access::OwnAccount,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/two-factor/remove",
            Access::OwnAccountFull,
            Proof::Receipt,
            kSession
        },
        {
            "POST",
            "/admin/session/two-factor/recovery-codes",
            Access::OwnAccountFull,
            Proof::Receipt,
            kSession
        },
        {
            "PUT",
            "/admin/session/operator-key",
            Access::OwnAccountFull,
            Proof::Receipt,
            kSession
        },
        {
            "GET",
            "/admin/session/all",
            Access::OwnAccountFull,
            Proof::Shown,
            kLook
        },
        {
            "DELETE",
            "/admin/session/all/*",
            Access::OwnAccountFull,
            Proof::Receipt,
            kSession
        },
        // keys for programs that act for this person: AccessKey.h
        {
            "GET",
            "/admin/access-keys",
            Access::OwnAccountFull,
            Proof::Shown,
            kLook
        }, // an admin sees everybody's
        {
            "POST",
            "/admin/access-keys",
            Access::OwnAccountFull,
            Proof::Receipt,
            kDone
        },
        {
            "DELETE",
            "/admin/access-keys/*",
            Access::OwnAccountFull,
            Proof::Receipt,
            kDone
        },
        // the fleet, read: nothing here holds a script's text or output
        {
            "GET",
            "/admin/fleet",
            Access::Viewer,
            Proof::Shown,
            "counts, for a warning before a rollout goes on; the version is named in the question"
        },
        {
            "GET",
            "/admin/trust",
            Access::Viewer,
            Proof::Approved,
            "KnownFleet and TrustOption: the root's, and never an older one than was seen"
        },
        {
            "GET",
            "/admin/signer",
            Access::Viewer,
            Proof::Shown,
            "what the server says of its own account; what that may do is in the trust file, and its request is proven (GET /admin/requests)"
        },
        {
            "GET",
            "/admin/enrollment",
            Access::Operator,
            Proof::Vouched,
            "MachineDesk::read and EnrolledMachine: a key or a name that nobody vouched for is said to be one"
        },
        {
            "POST",
            "/admin/enrollment/codes",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "DELETE",
            "/admin/enrollment/codes/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/machines/*/vouch",
            Access::Operator,
            Proof::Receipt,
            kDone
        }, // consoles check whose signature it is
        {
            "POST",
            "/admin/machines/*/access",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/requests",
            Access::Admin,
            Proof::Machine,
            "Renewal::provenBy: proven by the key it replaces; one without that proof takes its fingerprint, as its owner reads it out (certs::ReadOut)"
        },
        {
            "POST",
            "/admin/requests",
            Access::Operator,
            Proof::Receipt,
            kDone
        }, // one's own, to be granted by whoever has the root
        {
            "DELETE",
            "/admin/requests/*",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/signer",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        // commands that no person signs
        {
            "GET",
            "/admin/automation",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "POST",
            "/admin/automation/run",
            Access::Automatic,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/automation/runs/*/output",
            Access::Operator,
            Proof::Machine,
            "PageReader: what the server opened itself is marked as that"
        },
        {
            "POST",
            "/admin/automation/stop",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/automation/resume",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/automation/replace",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/policy",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/catalog",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/trust",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        // the repository: what counts of a release is who signed it, so a build system may bring one
        {
            "GET",
            "/admin/releases",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "POST",
            "/admin/releases/check",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/releases/source",
            Access::Admin,
            Proof::Shown,
            kLook
        },
        {
            "PUT",
            "/admin/releases/source",
            Access::Admin,
            Proof::Receipt,
            kDone
        }, // the token for GitHub
        {
            "DELETE",
            "/admin/releases/*/*",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/files",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "POST",
            "/admin/files",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "PUT",
            "/admin/files/*/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "DELETE",
            "/admin/files/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/files/queue",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/files/queue/*",
            Access::Operator,
            Proof::Machine,
            "MachineLetter: the operations by the machine's vouched key. How many there are and how far in all is only the server's word"
        },
        {
            "GET",
            "/admin/files/*",
            Access::Operator,
            Proof::Machine,
            "MachineLetter: the key of each parcel, by the machine's vouched key. Who has left one yet is only the server's word"
        },
        {
            "GET",
            "/admin/files/*/*/*/*",
            Access::Operator,
            Proof::Machine,
            "files::Parcel: each piece opens only in its place and with the key from the machine's letter"
        },
        {
            "POST",
            "/admin/uploads",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "PUT",
            "/admin/uploads/*/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "DELETE",
            "/admin/uploads/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/icons",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/machine-settings",
            Access::Operator,
            Proof::Shown,
            kLook
        },
        {
            "PUT",
            "/admin/machine-settings",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/machine-settings/machines/*",
            Access::Operator,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/machine-settings/states",
            Access::Operator,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/machine-settings/waiting",
            Access::Operator,
            Proof::Shown,
            kReadFirst
        },
        {
            "POST",
            "/admin/machine-settings/signed",
            Access::Operator,
            Proof::Receipt,
            kDone
        }, // machines check whose signature it is
        {
            "GET",
            "/admin/machines",
            Access::Viewer,
            Proof::Shown,
            kNames
        },
        {
            "GET",
            "/admin/machines/*",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/machines/*/installs",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/compliance",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/compliance/history",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/changes",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/live",
            Access::Viewer,
            Proof::Shown,
            "a WebSocket; see others()"
        }, // a WebSocket
        {
            "POST",
            "/admin/live",
            Access::Viewer,
            Proof::Shown,
            "a stream or a poll; see others()"
        }, // the same as a stream or a poll
        {
            "GET",
            "/admin/rules",
            Access::Viewer,
            Proof::Shown,
            "rules are not approved. A fix from one opens the script editor or the form, where it is read before it goes"
        },
        {
            "GET",
            "/admin/commands",
            Access::Viewer,
            Proof::Shown,
            "a list; a command that goes again is read from its envelope. A number that is too high makes machines refuse, never accept"
        },
        {
            "GET",
            "/admin/commands/*/machines",
            Access::Viewer,
            Proof::Shown,
            "outcomes; a retry goes to none but the machines that the command itself named"
        },
        {
            "GET",
            "/admin/commands/*/runs",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/jobs",
            Access::Viewer,
            Proof::Shown,
            "which jobs there are; the question names command and machine, and the agent finds its own job by the command"
        },
        {
            "GET",
            "/admin/schedules",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        // script text and output, install logs, and changes
        {
            "GET",
            "/admin/commands/*/script",
            Access::Operator,
            Proof::Shown,
            "ScriptOrigin says whether this computer knows it as sent, or has only the server's copy"
        },
        {
            "GET",
            "/admin/commands/*/output",
            Access::Operator,
            Proof::Machine,
            "PageReader and BundleReader: a script's output and collected files, each piece by the machine's vouched key, its place and the command. What other commands say is clear text, and only the server's word"
        },
        {
            "GET",
            "/admin/commands/*/envelope",
            Access::Operator,
            Proof::Approved,
            "SentCommand::read, for the id that was asked for"
        },
        {
            "GET",
            "/admin/machines/*/installs/*/output",
            Access::Operator,
            Proof::Shown,
            "a log as the server has it; it is not called the machine's own"
        },
        {
            "POST",
            "/admin/commands",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "PUT",
            "/admin/rules",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "PUT",
            "/admin/machines/*/about",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/tags",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/machine-categories",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "PUT",
            "/admin/machine-categories",
            Access::Approving,
            Proof::Receipt,
            kDone
        }, // they steer settings and what is offered
        {
            "POST",
            "/admin/machine-categories/values",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/smart-groups",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "PUT",
            "/admin/smart-groups",
            Access::Operator,
            Proof::Receipt,
            kDone
        }, // one an assignment uses needs more: MachineSorting
        {
            "GET",
            "/admin/alerts",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "POST",
            "/admin/alerts/acknowledge",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/alerts/silence",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/alerts/settings",
            Access::Admin,
            Proof::Shown,
            kLook
        },   // addresses, and the mail server
        {
            "PUT",
            "/admin/alerts/settings",
            Access::Admin,
            Proof::Receipt,
            kDone
        }, // where the server connects to
        {
            "POST",
            "/admin/alerts/test",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/help",
            Access::Viewer,
            Proof::Shown,
            kLook
        }, // with what people wrote: their form says who reads it
        {
            "POST",
            "/admin/help/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "DELETE",
            "/admin/machines/*",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/exceptions",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "PUT",
            "/admin/exceptions/*/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "DELETE",
            "/admin/exceptions/*/*",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/software-requests",
            Access::Operator,
            Proof::Shown,
            kLook
        }, // with what people wrote
        // which software is put on which machines: the server signs that for them
        {
            "POST",
            "/admin/software-requests/*",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/assignments",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "POST",
            "/admin/assignments",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/assignments/preview",
            Access::Operator,
            Proof::Shown,
            "how many it would reach; the server approves assignments, and only within what a person granted"
        },
        {
            "GET",
            "/admin/assignments/*",
            Access::Viewer,
            Proof::Shown,
            kLook
        },
        {
            "DELETE",
            "/admin/assignments/*",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/assignments/*/confirm",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/assignments/*/retry",
            Access::Approving,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/wake",
            Access::Operator,
            Proof::Shown,
            "hardware addresses; the worst a false one does is wake the wrong machine, or none"
        }, // hardware addresses
        {
            "GET",
            "/admin/rollout",
            Access::Viewer,
            Proof::Shown,
            "what each ring has; recall and going back name the versions in the question, and a ring of commands its machines; all stop when that has changed since"
        },
        // the server's record, commands waiting for a second signature, and screen sharing
        {
            "GET",
            "/admin/audit",
            Access::Operator,
            Proof::Shown,
            kLook
        },
        {
            "GET",
            "/admin/pending",
            Access::Operator,
            Proof::Approved,
            "CommandReview: the first person's approval is checked, and the second approves the same bytes"
        },
        {
            "POST",
            "/admin/pending",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/pending/*/cosign",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/pending/*/decline",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/drafts",
            Access::Operator,
            Proof::Shown,
            kReadFirst
        },
        {
            "POST",
            "/admin/drafts",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/drafts/*",
            Access::Viewer,
            Proof::Shown,
            kLook
        }, // only what became of it
        {
            "POST",
            "/admin/drafts/*/decline",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/drafts/*/sent",
            Access::Operator,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/desk",
            Access::Operator,
            Proof::Shown,
            "which sessions run; who sits at the other end is proven by SessionProof"
        },
        {
            "POST",
            "/admin/desk/ticket",
            Access::Operator,
            Proof::Shown,
            "a place to meet; SessionProof shows that the machine is there"
        },
        // accounts and the server
        {
            "GET",
            "/admin/accounts",
            Access::Admin,
            Proof::Shown,
            kLook
        },
        {
            "POST",
            "/admin/accounts",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "PUT",
            "/admin/accounts/*",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/accounts/*/password",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/accounts/*/reset-two-factor",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "POST",
            "/admin/accounts/*/link",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/accounts/*/sessions",
            Access::Admin,
            Proof::Shown,
            kLook
        },
        {
            "DELETE",
            "/admin/accounts/*/sessions/*",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
        {
            "GET",
            "/admin/settings",
            Access::Admin,
            Proof::Shown,
            kLook
        },
        {
            "PUT",
            "/admin/settings",
            Access::Admin,
            Proof::Receipt,
            kDone
        },
    };

    return table;
}

bool EndpointTable::matches(std::string_view pattern, std::string_view path)
{
    while (!pattern.empty() && !path.empty())
    {
        const std::size_t least = std::min(pattern.find('/', 1), pattern.size());
        const std::size_t otherLeast = std::min(path.find('/', 1), path.size());

        const std::string_view want = pattern.substr(0, least);
        const std::string_view got = path.substr(0, otherLeast);
        if (want == "/*" ? got.size() < 2 : want != got)
        {
            return false;
        }

        pattern.remove_prefix(least);
        path.remove_prefix(otherLeast);
    }

    return pattern.empty() && path.empty();
}

EndpointTable::Match EndpointTable::find(std::string_view method, std::string_view path)
{
    Match match;

    for (const Endpoint& e : all())
    {
        if (!matches(e.pattern, path))
        {
            continue;
        }

        match.pathKnown = true;

        if (e.method == method)
        {
            match.endpoint = &e;
        }
    }

    return match;
}

} // namespace updraft::accounts

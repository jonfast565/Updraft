#include "updraft/accounts/EndpointTable.h"

#include <algorithm>

namespace updraft::accounts {

const std::vector<Endpoint> &EndpointTable::all()
{
    static const std::vector<Endpoint> table = {
        // signing in, and one's own session and account
        {"GET", "/admin/sign-in", Access::Open},
        {"POST", "/admin/session", Access::Open},
        {"POST", "/admin/session/code", Access::Open},
        {"POST", "/admin/session/sso/start", Access::Open},
        {"POST", "/admin/session/sso/finish", Access::Open},
        {"POST", "/admin/session/renew", Access::Renewal},
        {"DELETE", "/admin/session", Access::Renewal},
        {"GET", "/admin/session", Access::SignedIn},
        {"POST", "/admin/session/password", Access::OwnAccount},
        {"POST", "/admin/session/confirm", Access::OwnAccountFull},
        {"POST", "/admin/session/two-factor", Access::OwnAccount},
        {"POST", "/admin/session/two-factor/confirm", Access::OwnAccount},
        {"POST", "/admin/session/two-factor/remove", Access::OwnAccountFull},
        {"POST", "/admin/session/two-factor/recovery-codes", Access::OwnAccountFull},
        {"PUT", "/admin/session/operator-key", Access::OwnAccountFull},
        {"GET", "/admin/session/all", Access::OwnAccountFull},
        {"DELETE", "/admin/session/all/*", Access::OwnAccountFull},
        // keys for programs that act for this person: AccessKey.h
        {"GET", "/admin/access-keys", Access::OwnAccountFull},   // an admin sees everybody's
        {"POST", "/admin/access-keys", Access::OwnAccountFull},
        {"DELETE", "/admin/access-keys/*", Access::OwnAccountFull},
        // the fleet, read: nothing here holds a script's text or output
        {"GET", "/admin/fleet", Access::Viewer},
        {"GET", "/admin/trust", Access::Viewer},
        {"GET", "/admin/signer", Access::Viewer},
        {"GET", "/admin/enrolment", Access::Operator},
        {"POST", "/admin/enrolment/codes", Access::Operator},
        {"DELETE", "/admin/enrolment/codes/*", Access::Operator},
        {"POST", "/admin/machines/*/vouch", Access::Operator},   // consoles check whose signature it is
        {"POST", "/admin/machines/*/access", Access::Admin},
        {"GET", "/admin/requests", Access::Admin},
        {"POST", "/admin/requests", Access::Operator},   // one's own, to be granted by whoever has the root
        {"DELETE", "/admin/requests/*", Access::Admin},
        {"POST", "/admin/signer", Access::Approving},
        // commands that no person signs
        {"GET", "/admin/automation", Access::Viewer},
        {"POST", "/admin/automation/run", Access::Automatic},
        {"GET", "/admin/automation/runs/*/output", Access::Operator},
        {"POST", "/admin/automation/stop", Access::Operator},
        {"POST", "/admin/automation/resume", Access::Approving},
        {"POST", "/admin/automation/replace", Access::Approving},
        {"POST", "/admin/policy", Access::Approving},
        {"POST", "/admin/catalog", Access::Approving},
        {"POST", "/admin/trust", Access::Approving},
        // the repository: what counts of a release is who signed it, so a build system may bring one
        {"GET", "/admin/releases", Access::Viewer},
        {"DELETE", "/admin/releases/*/*", Access::Admin},
        {"POST", "/admin/uploads", Access::Operator},
        {"PUT", "/admin/uploads/*/*", Access::Operator},
        {"DELETE", "/admin/uploads/*", Access::Operator},
        {"POST", "/admin/icons", Access::Admin},
        {"GET", "/admin/machine-settings", Access::Operator},
        {"PUT", "/admin/machine-settings", Access::Approving},
        {"GET", "/admin/machine-settings/machines/*", Access::Operator},
        {"GET", "/admin/machine-settings/states", Access::Operator},
        {"GET", "/admin/machine-settings/waiting", Access::Operator},
        {"POST", "/admin/machine-settings/signed", Access::Operator},   // machines check whose signature it is
        {"GET", "/admin/machines", Access::Viewer},
        {"GET", "/admin/machines/*", Access::Viewer},
        {"GET", "/admin/machines/*/installs", Access::Viewer},
        {"GET", "/admin/compliance", Access::Viewer},
        {"GET", "/admin/compliance/history", Access::Viewer},
        {"GET", "/admin/changes", Access::Viewer},
        {"GET", "/admin/live", Access::Viewer},    // a WebSocket
        {"POST", "/admin/live", Access::Viewer},   // the same as a stream or a poll
        {"GET", "/admin/rules", Access::Viewer},
        {"GET", "/admin/commands", Access::Viewer},
        {"GET", "/admin/commands/*/machines", Access::Viewer},
        {"GET", "/admin/commands/*/runs", Access::Viewer},
        {"GET", "/admin/jobs", Access::Viewer},
        {"GET", "/admin/schedules", Access::Viewer},
        // script text and output, install logs, and changes
        {"GET", "/admin/commands/*/script", Access::Operator},
        {"GET", "/admin/commands/*/output", Access::Operator},
        {"GET", "/admin/commands/*/envelope", Access::Operator},
        {"GET", "/admin/machines/*/installs/*/output", Access::Operator},
        {"POST", "/admin/commands", Access::Operator},
        {"PUT", "/admin/rules", Access::Operator},
        {"PUT", "/admin/machines/*/about", Access::Operator},
        {"POST", "/admin/tags", Access::Operator},
        {"GET", "/admin/machine-categories", Access::Viewer},
        {"PUT", "/admin/machine-categories", Access::Approving},   // they steer settings and what is offered
        {"POST", "/admin/machine-categories/values", Access::Approving},
        {"GET", "/admin/smart-groups", Access::Viewer},
        {"PUT", "/admin/smart-groups", Access::Operator},   // one an assignment uses needs more: MachineSorting
        {"GET", "/admin/alerts", Access::Viewer},
        {"POST", "/admin/alerts/acknowledge", Access::Operator},
        {"POST", "/admin/alerts/silence", Access::Operator},
        {"GET", "/admin/alerts/settings", Access::Admin},   // addresses, and the mail server
        {"PUT", "/admin/alerts/settings", Access::Admin},   // where the server connects to
        {"POST", "/admin/alerts/test", Access::Admin},
        {"GET", "/admin/help", Access::Viewer},   // with what people wrote: their form says who reads it
        {"POST", "/admin/help/*", Access::Operator},
        {"DELETE", "/admin/machines/*", Access::Admin},
        {"GET", "/admin/exceptions", Access::Viewer},
        {"PUT", "/admin/exceptions/*/*", Access::Operator},
        {"DELETE", "/admin/exceptions/*/*", Access::Operator},
        {"GET", "/admin/software-requests", Access::Operator},   // with what people wrote
        // which software is put on which machines: the server signs that for them
        {"POST", "/admin/software-requests/*", Access::Approving},
        {"GET", "/admin/assignments", Access::Viewer},
        {"POST", "/admin/assignments", Access::Approving},
        {"POST", "/admin/assignments/preview", Access::Operator},
        {"GET", "/admin/assignments/*", Access::Viewer},
        {"DELETE", "/admin/assignments/*", Access::Approving},
        {"POST", "/admin/assignments/*/confirm", Access::Approving},
        {"POST", "/admin/assignments/*/retry", Access::Approving},
        {"GET", "/admin/wake", Access::Operator},   // hardware addresses
        {"GET", "/admin/rollout", Access::Viewer},
        // the server's record, commands waiting for a second signature, and screen sharing
        {"GET", "/admin/audit", Access::Operator},
        {"GET", "/admin/pending", Access::Operator},
        {"POST", "/admin/pending", Access::Operator},
        {"POST", "/admin/pending/*/cosign", Access::Operator},
        {"POST", "/admin/pending/*/decline", Access::Operator},
        {"GET", "/admin/drafts", Access::Operator},
        {"POST", "/admin/drafts", Access::Operator},
        {"GET", "/admin/drafts/*", Access::Viewer},   // only what became of it
        {"POST", "/admin/drafts/*/decline", Access::Operator},
        {"POST", "/admin/drafts/*/sent", Access::Operator},
        {"GET", "/admin/desk", Access::Operator},
        {"POST", "/admin/desk/ticket", Access::Operator},
        // accounts and the server
        {"GET", "/admin/accounts", Access::Admin},
        {"POST", "/admin/accounts", Access::Admin},
        {"PUT", "/admin/accounts/*", Access::Admin},
        {"POST", "/admin/accounts/*/password", Access::Admin},
        {"POST", "/admin/accounts/*/reset-two-factor", Access::Admin},
        {"POST", "/admin/accounts/*/link", Access::Admin},
        {"GET", "/admin/accounts/*/sessions", Access::Admin},
        {"DELETE", "/admin/accounts/*/sessions/*", Access::Admin},
        {"GET", "/admin/settings", Access::Admin},
        {"PUT", "/admin/settings", Access::Admin},
    };
    return table;
}

bool EndpointTable::matches(std::string_view pattern, std::string_view path)
{
    while (!pattern.empty() && !path.empty()) {
        const std::size_t p = std::min(pattern.find('/', 1), pattern.size()), q = std::min(path.find('/', 1), path.size());
        const std::string_view want = pattern.substr(0, p), got = path.substr(0, q);
        if (want == "/*" ? got.size() < 2 : want != got) return false;
        pattern.remove_prefix(p);
        path.remove_prefix(q);
    }
    return pattern.empty() && path.empty();
}

EndpointTable::Match EndpointTable::find(std::string_view method, std::string_view path)
{
    Match m;
    for (const Endpoint &e : all()) {
        if (!matches(e.pattern, path)) continue;
        m.pathKnown = true;
        if (e.method == method) m.endpoint = &e;
    }
    return m;
}

} // namespace updraft::accounts

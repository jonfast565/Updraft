#include "ListCheck.h"

#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/people_ui/ApproversDesk.h"

namespace updraft::fleet_ui
{

using base::Time;
using certs::Renewal;
using certs::RenewalRound;
using keys::KnownFleet;
using ui_style::Tone;

// Whether the root chosen on this computer approved what the server handed out. Nothing it says about anybody counts
// before that.
void ListCheck::look()
{
    m_doubt.clear();

    if (!m_work.round() || m_work.round()->json.empty())
    {
        return;
    }

    if (!m_work.file())
    {
        m_doubt = ApproversDesk::tr("The server's trust file can't be read: %1")
                      .arg(ServerReason::text(400, m_work.problem()));
        return;
    }

    const RenewalRound& round = *m_work.round();
    Trust known = KnownFleet::shared().trust();
    std::string why;
    if (!KnownFleet::shared().root())
    {
        m_doubt = ApproversDesk::tr("Not checked: no root certificate is chosen on this computer.");
    }
    else if (known.take(round.json, round.signature, &why, round.roots) == Trust::Taken::Refused)
    {
        m_doubt = ApproversDesk::tr("The root chosen on this computer did not vouch for this list: %1")
                      .arg(ServerReason::text(400, QString::fromStdString(why)));
    }
    else if (known.json() != round.json)
    {
        m_doubt = ApproversDesk::tr("The server's list is older than the one on this computer. Check why.");
    }
}

// The proof counts only against a list that the chosen root vouched for: otherwise the server may have made up both.
bool ListCheck::proven(Renewal::State s)
{
    return s == Renewal::State::Ready || s == Renewal::State::Alone;
}

QString ListCheck::waitsAs(Renewal::State s) const
{
    return proven(s) && !m_doubt.isEmpty() ? ApproversDesk::tr("Renewal, not checked") : ApproverChange::waitsAs(s);
}

} // namespace updraft::fleet_ui

// +--------------------------------------------------------------------------------------------------+
// | File:        OfferedSession.h                                                                    |
// | Description: Between the agent's words and a desk::HostSession.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/client/DeskClient.h"
#include "updraft/client/DeskOffer.h"
#include "updraft/desk/HostSession.h"
#include "updraft/desk_helper/Export.h"
#include "updraft/desk_net/RelayLink.h"

namespace updraft::desk_helper
{

// Between the agent's words and a desk::HostSession.
class UPDRAFT_DESK_HELPER_EXPORT OfferedSession
{
public:
    static desk::HostSession::Options options(const client::DeskOffer& offer);
    // `approvedBy`: the agent's answer to deskSign.
    static void start(desk::HostSession* session, const fleet::DesktopGrant& grant, const base::Json& approvedBy);
    static void note(client::DeskClient::Doing* doing, desk::SoundLine line, bool on);
    static base::Json summary(const desk::HostSession::Summary& s); // for deskEnded
};

} // namespace updraft::desk_helper

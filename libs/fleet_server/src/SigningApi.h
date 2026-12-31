// +--------------------------------------------------------------------------------------------------+
// | File:        SigningApi.h                                                                        |
// | Description: What this server signs and hands out: policy, catalogue, certificates and the trust |
// |              file, the machines' settings, and the releases in its folder.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Caller.h"
#include "LiveChannel.h"
#include "ReleaseFollower.h"
#include "Repository.h"
#include "ServerApprover.h"
#include "SettingsDesk.h"
#include "TrustDesk.h"
#include "UpdateNews.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What this server signs and hands out: policy, catalogue, certificates and the trust file, the machines' settings, and
// the releases in its folder. Who may cause a signature was decided at the door (AccountsApi, Access::Approving).
class SigningApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    struct Around
    {
        ServerApprover& approver;
        TrustDesk& trustDesk;
        SettingsDesk& settings;
        Repository& repository;
        const std::unique_ptr<ReleaseFollower>& follower; // null until the server has started, or for good
        UpdateNews& news;
        LiveChannel& live;
    };

    explicit SigningApi(Around around)
        : m_around(std::move(around))
    {}

    bool handle(const ResponderPtr& s, const Request& r, const Caller& caller); // false for a path it does not own
    void tellOfUpdates(); // the machines it concerns, when the folder has another policy, catalogue or trust file

private:
    bool approver(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool repository(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool settings(const ResponderPtr& s, const Request& r, const Caller& caller);

    Around m_around;
};

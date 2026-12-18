#pragma once
#include "updraft/agent/Export.h"
#include "updraft/model/InstallSchedule.h"

#include <QDateTime>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QSet>
#include <QTime>
#include <optional>

namespace updraft::agent {

// MaintenanceWindow and InstallSchedule live in the model library (a policy uses them too).
using updraft::InstallSchedule;
using updraft::MaintenanceWindow;

// "http://host:3128", "https://host:8443" (HTTP CONNECT) or "socks5://host:1080"; credentials may be embedded.
UPDRAFT_AGENT_EXPORT std::optional<QNetworkProxy> parseProxy(const QString &url, QString *error);

} // namespace updraft::agent

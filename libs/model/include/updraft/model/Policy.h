#pragma once
#include "updraft/model/Export.h"
#include "updraft/core/Version.h"
#include "updraft/model/InstallSchedule.h"

#include <QDateTime>

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <optional>

namespace updraft {

struct UPDRAFT_MODEL_EXPORT ChannelTarget {
    Version version;
    int rolloutPct = 100;             // 0..100
    std::optional<Version> previous;  // where machines outside the rollout / recalled go
    // Machines that ask before installing (agent install_mode "ask" / "download-only") install this version anyway once
    // it has waited this long for approval (a security fix). -1 = never forced.
    int forceAfterHours = -1;
    // Scheduled install: machines download this version at once but do not install it before this moment (a date and
    // time; without a UTC offset it is each machine's local time). The publisher's floor: nothing overrides it.
    std::optional<QDateTime> installAt;
    // Machines outside the staged rollout download the target anyway and hold it, so widening the rollout installs at once.
    bool predownload = false;
    // A version to download and hold without making it the target yet (announce now, release later).
    std::optional<Version> next;
};

struct UPDRAFT_MODEL_EXPORT ProductPolicy {
    QHash<QString, ChannelTarget> channels;                       // "stable" -> target
    QSet<QString> recalled;                                       // version strings without build metadata
    QHash<QString, Version> pins;                                 // "machine:<id>" | "host-group:<g>"
    QHash<QString, QHash<QString, Version>> platformOverrides;    // platform -> channel -> version
    QHash<QString, InstallSchedule> schedules;                    // "host-group:<g>" -> when its machines may install

    bool isRecalled(const Version &v) const { return recalled.contains(v.withoutBuild().toString()); }
};

// channels.json from the policy repo: the central push / recall control plane.
struct UPDRAFT_MODEL_EXPORT Policy {
    qint64 serial = 0;
    // Written only when a newer key is used (install_at, predownload, next, schedules). An agent refuses a policy whose
    // format is newer than it understands, so it never installs at the wrong time because it ignored a key.
    int format = 1;
    static constexpr int kSupportedFormat = 2;
    QHash<QString, ProductPolicy> products;

    static std::optional<Policy> fromJson(const QByteArray &json, QString *error = nullptr);
};

struct UPDRAFT_MODEL_EXPORT ResolveContext {
    QString product;
    QString channel = QStringLiteral("stable");
    QString platform;                  // currentPlatformId()
    QString machineId;
    QStringList hostGroups;
    std::optional<Version> installed;
};

struct UPDRAFT_MODEL_EXPORT Resolution {
    enum class Action { None, Install, Upgrade, Downgrade, Blocked };
    Action action = Action::None;
    std::optional<Version> target;
    QString reason;
};

// Precedence: machine pin > host-group pin > platform override > channel (+ staged rollout).
// Recalled versions are never targeted; machines running one are moved to `previous`.
UPDRAFT_MODEL_EXPORT Resolution resolve(const Policy &policy, const ResolveContext &ctx);

} // namespace updraft

#pragma once
#include "updraft/fleet/Export.h"
#include <QJsonObject>
#include <QString>
#include <QVariant>
#include <optional>

namespace updraft::fleet {

enum class RuleOp { Eq, Ne, Lt, Le, Gt, Ge, VersionGe, VersionLt, Present, Absent };

// "fact <op> value", optionally limited to machines in a host group (empty = everyone).
struct UPDRAFT_FLEET_EXPORT ComplianceRule {
    QString id;          // [a-z0-9._-]{1,40}
    QString title;       // shown in the console, at most 120 characters
    QString fact;        // fact key, e.g. "agent.version", "product.acme.installed"
    RuleOp op = RuleOp::Eq;
    QVariant value;      // string, number or bool; unused for Present/Absent
    QString hostGroup;   // scope; empty = all machines
};

// Rules come from an admin-edited JSON document, so parsing validates every field and rejects the whole rule on any
// problem (with a reason) instead of guessing.
class UPDRAFT_FLEET_EXPORT RuleParser {
public:
    static std::optional<ComplianceRule> fromJson(const QJsonObject &o, QString *why = nullptr);
    static QJsonObject toJson(const ComplianceRule &r);
    static QString opName(RuleOp op);
    static std::optional<RuleOp> opFromName(const QString &name);
};

} // namespace updraft::fleet

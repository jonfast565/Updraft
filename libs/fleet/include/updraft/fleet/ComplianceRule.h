#pragma once
#include "updraft/fleet/Export.h"
#include <QJsonObject>
#include <QString>
#include <QVariant>
#include <optional>

namespace updraft::fleet {

enum class RuleOp { Eq, Ne, Lt, Le, Gt, Ge, VersionGe, VersionLt, Present, Absent, VersionGt, VersionLe, Contains, StartsWith };

// One test of one fact: "fact <op> value".
struct Condition {
    QString fact;        // fact key, e.g. "agent.version", "product.acme.installed"
    RuleOp op = RuleOp::Eq;
    QVariant value;      // string, number or bool; unused for Present/Absent
};

// A condition (fact/op/value), or when `expr` is set a tree of them, optionally limited to machines in a host group
// (empty = everyone). `expr` nodes: {"all":[node...]}, {"any":[node...]}, {"not":node}, or a leaf {"fact","op","value"}.
struct UPDRAFT_FLEET_EXPORT ComplianceRule : Condition {
    static constexpr int kMaxDepth = 8;
    static constexpr int kMaxLeaves = 32;
    QString id;          // [a-z0-9._-]{1,40}
    QString title;       // shown in the console, at most 120 characters
    QString hostGroup;   // scope; empty = all machines
    QJsonObject expr;    // empty = the single condition above
};

// Rules come from an admin-edited JSON document, so parsing validates every field and rejects the whole rule on any
// problem (with a reason) instead of guessing.
class UPDRAFT_FLEET_EXPORT RuleParser {
public:
    static std::optional<Condition> conditionFromJson(const QJsonObject &o, QString *why = nullptr);
    static QJsonObject conditionToJson(const Condition &c);
    static bool validExpr(const QJsonObject &node, int depth, int *leaves, QString *why);
    static std::optional<ComplianceRule> fromJson(const QJsonObject &o, QString *why = nullptr);
    static QJsonObject toJson(const ComplianceRule &r);
    static QString opName(RuleOp op);
    static std::optional<RuleOp> opFromName(const QString &name);
};

} // namespace updraft::fleet

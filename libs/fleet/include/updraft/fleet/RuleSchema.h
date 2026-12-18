#pragma once
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet/Export.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::fleet {

// The one definition of what a rule may talk about. The parser checks against it, the highlighter and completion read it,
// and docs/rule-language.md is generated from it (a test fails when they differ), so they cannot drift apart.
enum class FieldType { Text, Number, Bool, Version, Size, Duration };

struct UPDRAFT_FLEET_EXPORT Unit {
    QString name;       // "GB", "m"
    double factor;      // how many of the field's base unit one of these is
};

struct UPDRAFT_FLEET_EXPORT FieldDef {
    QString name;          // "free"
    FieldType type;
    QString factKey;       // the fact the agent reports: "disk.free_gb"; "%1" stands for the object's key (product name)
    QString baseUnit;      // for Size/Duration: the unit the fact is reported in ("GB", "min")
    QString description;
};

struct UPDRAFT_FLEET_EXPORT ObjectDef {
    QString name;          // "disk"
    QString description;
    bool keyed = false;    // true: written object.<key>.field, e.g. product.acme-app.installed
    QList<FieldDef> fields;
};

// A path such as "disk.free" resolved to its definition and the fact key it reads.
struct UPDRAFT_FLEET_EXPORT ResolvedField {
    const ObjectDef *object = nullptr;
    const FieldDef *field = nullptr;
    QString factKey;
    QString objectKey;     // the product name for keyed objects
};

class UPDRAFT_FLEET_EXPORT RuleSchema {
public:
    static const QList<ObjectDef> &objects();
    static const QList<Unit> &sizeUnits();        // base: the field's baseUnit
    static const QList<Unit> &durationUnits();
    static QStringList keywords();

    // Operators the language allows on a type, as written ("==", "contains"...). "exists" and "missing" always apply.
    static QStringList operatorsFor(FieldType t);
    static bool allows(FieldType t, const QString &op);
    static RuleOp ruleOp(FieldType t, const QString &op);   // the engine operator; only for allowed ops
    static QString opText(FieldType t, RuleOp op);          // the reverse, for printing
    static QString typeName(FieldType t);

    // Why a path does not resolve is in `*why` ("unknown object 'dsk'; objects are agent, ..."), with the nearest names.
    static std::optional<ResolvedField> resolve(const QString &path, QString *why = nullptr);
    static QString pathFor(const QString &factKey);         // reverse lookup; empty when no field reads that fact
    static const Unit *findUnit(FieldType t, const QString &name);
    static QString markdown();                              // docs/rule-language.md's reference tables
};

} // namespace updraft::fleet

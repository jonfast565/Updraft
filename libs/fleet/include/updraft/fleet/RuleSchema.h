#pragma once
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

// The one definition of what a rule may talk about. The parser checks against it, the highlighter and completion read it,
// and docs/rule-language.md is generated from it (a test fails when they differ), so they cannot drift apart.
// Package is an OS package's version, written in quotes and ordered as the machine's package manager orders it.
// Choice is text with a fixed set of answers (FieldDef::choices), so a misspelt one is an error, not a rule that never matches.
enum class FieldType { Text, Number, Bool, Version, Size, Duration, Choice, Package };

struct UPDRAFT_FLEET_EXPORT Unit {
    std::string name;       // "GB", "m"
    double factor;      // how many of the field's base unit one of these is
};

struct UPDRAFT_FLEET_EXPORT FieldDef {
    std::string name;          // "free"
    FieldType type;
    std::string factKey;       // the fact the agent reports: "disk.free_gb"; "%1" stands for the object's key (product name)
    std::string baseUnit;      // for Size/Duration: the unit the fact is reported in ("GB", "min")
    std::string description;
    bool mayBeUnknown = false;            // the agent says "unknown" when it could not find out; no rule on the field passes then
    std::vector<std::string> choices = {};   // for Choice: the answers there are, "unknown" not among them
};

struct UPDRAFT_FLEET_EXPORT ObjectDef {
    std::string name;          // "disk"
    std::string description;
    bool keyed = false;    // true: written object.<key>.field, e.g. product.acme-app.installed
    std::vector<FieldDef> fields;
};

// A path such as "disk.free" resolved to its definition and the fact key it reads.
struct UPDRAFT_FLEET_EXPORT ResolvedField {
    const ObjectDef *object = nullptr;
    const FieldDef *field = nullptr;
    std::string factKey;
    std::string objectKey;     // the product name for keyed objects
};

class UPDRAFT_FLEET_EXPORT RuleSchema {
public:
    static const std::vector<ObjectDef> &objects();
    static const std::vector<Unit> &sizeUnits();        // base: the field's baseUnit
    static const std::vector<Unit> &durationUnits();
    static std::vector<std::string> keywords();

    // Operators the language allows on a type, as written ("==", "contains"...). "exists" and "missing" always apply.
    static std::vector<std::string> operatorsFor(FieldType t);
    static bool allows(FieldType t, std::string_view op);
    static RuleOp ruleOp(FieldType t, std::string_view op);   // the engine operator; only for allowed ops
    static std::string opText(FieldType t, RuleOp op);          // the reverse, for printing
    static std::string typeName(FieldType t);

    // Why a path does not resolve is in `*why` ("unknown object 'dsk'; objects are agent, ..."), with the nearest names.
    static std::optional<ResolvedField> resolve(std::string_view path, std::string *why = nullptr);
    static std::string pathFor(std::string_view factKey);         // reverse lookup; empty when no field reads that fact
    // Whether a reported value says nothing: a mayBeUnknown field whose fact is not one of its answers (or not a number).
    static bool saysUnknown(std::string_view factKey, const base::Json &fact);
    static const Unit *findUnit(FieldType t, std::string_view name);
    static std::string markdown();                              // docs/rule-language.md's reference tables
};

} // namespace updraft::fleet

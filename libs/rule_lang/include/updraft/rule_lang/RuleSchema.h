// +--------------------------------------------------------------------------------------------------+
// | File:        RuleSchema.h                                                                        |
// | Description: The single definition of the objects, fields, types, units and operators of         |
// |              compliance rules.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/ObjectDef.h"
#include "updraft/rule_lang/ResolvedField.h"
#include "updraft/rule_lang/RuleOp.h"
#include "updraft/rule_lang/Unit.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

class UPDRAFT_RULE_LANG_EXPORT RuleSchema
{
public:
    static const std::vector<ObjectDef>& objects();
    static const std::vector<Unit>& sizeUnits(); // base: the field's baseUnit
    static const std::vector<Unit>& durationUnits();
    static std::vector<std::string> keywords();

    // Operators the language allows on a type, as written ("==", "contains"...). "exists" and "missing" always apply.
    static std::vector<std::string> operatorsFor(FieldType t);
    static bool allows(FieldType t, std::string_view op);
    static RuleOp ruleOp(FieldType t, std::string_view op); // the engine operator; only for allowed ops
    static std::string opText(FieldType t, RuleOp op);      // the reverse, for printing
    static std::string typeName(FieldType t);

    // Why a path does not resolve is in `*why` ("unknown object 'dsk'; objects are agent, ..."), with the nearest
    // names.
    static std::optional<ResolvedField> resolve(std::string_view path, std::string* why = nullptr);
    static std::string pathFor(std::string_view factKey); // reverse lookup; empty when no field reads that fact
    // Whether a reported value says nothing: a mayBeUnknown field whose fact is not one of its answers (or not a
    // number).
    static bool saysUnknown(std::string_view factKey, const base::Json& fact);
    static const Unit* findUnit(FieldType t, std::string_view name);
    static std::string markdown(); // docs/rule-language.md's reference tables

private:
    static int distance(const std::u16string& a, const std::u16string& word);
    static std::string nearest(std::string_view word, const std::vector<std::string>& choices);
    static std::string suggest(std::string_view word, const std::vector<std::string>& choices);
    static bool startsWith(std::string_view s, std::string_view p);
    static bool endsWith(std::string_view s, std::string_view p);
    static std::vector<std::string> unitNames(const std::vector<Unit>& units);
    // The path when the field, or one of the object's, reads that fact; "" = no.
    static std::string pathOf(const ObjectDef& object, const FieldDef& field, std::string_view factKey);
    static std::string pathIn(const ObjectDef& object, std::string_view factKey);
};

} // namespace updraft::fleet

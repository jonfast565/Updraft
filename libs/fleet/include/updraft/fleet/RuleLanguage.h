#pragma once
// The rule language. Rules read like sentences and compile to the same ComplianceRule the JSON form carries.
//
//   file      = { rule } ;
//   rule      = "rule" id [ string ] [ "for" "group" string ] ":" expr ;
//   expr      = and { "or" and } ;
//   and       = unary { "and" unary } ;
//   unary     = "not" unary | "(" expr ")" | condition ;
//   condition = path ( "exists" | "missing" | op value ) ;
//   op        = "==" | "!=" | "<" | "<=" | ">" | ">=" | "contains" | "startswith" ;   (which ones depends on the type)
//   value     = string | number | version | "true" | "false" | number unit ;           (which one depends on the type)
//   path      = object "." field | object "." name "." field ;                         (see RuleSchema)
//   comment   = "#" { any } end-of-line ;
//
//   rule disk-space "10 GB free": disk.free >= 10 GB
//   rule agent-current "Agent is current" for group "lab": agent.version >= 1.2.0 and not os.kernel startswith "20."
//
// Strict: the whole text parses or nothing is returned. Every problem carries its position; an unknown name, an operator
// the field's type does not allow, a value of the wrong type or a missing unit is an error, never a guess.
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet/Export.h"

#include <QList>
#include <QString>
#include <optional>

namespace updraft::fleet {

struct UPDRAFT_FLEET_EXPORT Diagnostic {
    int offset = 0, length = 0;   // characters into the text
    int line = 1, column = 1;     // 1-based
    QString message;
};

struct UPDRAFT_FLEET_EXPORT Token {
    enum Kind { Word, Number, Version, String, Op, LParen, RParen, Colon, Comment, Error };
    Kind kind = Error;
    int offset = 0, length = 0;
    QString text;                 // for strings, the unescaped content
};

class UPDRAFT_FLEET_EXPORT RuleLanguage {
public:
    static constexpr int kMaxChars = 64 * 1024;
    static constexpr int kMaxRules = 200;

    struct Result {
        QList<ComplianceRule> rules;     // empty unless there are no errors
        QList<Diagnostic> errors;        // in text order
        bool ok() const { return errors.isEmpty(); }
    };

    static Result parse(const QString &text);
    // Tokens in text order, comments included; lexical problems are appended to `errors` when given.
    static QList<Token> tokenize(const QString &text, QList<Diagnostic> *errors = nullptr);

    // Rules back as text. A rule that reads facts outside the schema cannot be written; `unwritable` names those.
    static QString print(const QList<ComplianceRule> &rules, QStringList *unwritable = nullptr);
    static std::optional<QString> printRule(const ComplianceRule &rule);
};

} // namespace updraft::fleet

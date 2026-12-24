#pragma once
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet_ui/Export.h"

#include <QPalette>
#include <QSyntaxHighlighter>

#include <optional>
#include <vector>

namespace updraft::fleet_ui {

enum class RuleToken { Plain, Keyword, Object, Name, Field, Operator, Number, Unit, String, Version, Comment, Punct };

struct RuleSpan {
    int offset, length;
    RuleToken kind;
    friend bool operator==(const RuleSpan &a, const RuleSpan &b) { return a.offset == b.offset && a.length == b.length && a.kind == b.kind; }
};

// Colours the rule language from the schema: keywords, the object and field of a path, operators, values and units, and
// underlines what the strict parser rejects. The parse runs once per document revision, not once per line.
class UPDRAFT_FLEET_UI_EXPORT RuleHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit RuleHighlighter(QTextDocument *doc);
    void setConditionOnly();   // the text is one condition, not rules
    void setDark(bool dark);   // for a Qt Quick text, which does not follow the application's palette
    static QList<RuleSpan> classify(const QString &text);
    const std::vector<fleet::Diagnostic> &diagnostics();
    QTextCharFormat formatFor(RuleToken kind) const;

protected:
    void highlightBlock(const QString &line) override;

private:
    void analyze();
    QPalette palette() const;
    std::optional<bool> m_dark;
    bool m_stale = true, m_repainting = false, m_conditionOnly = false;
    QList<RuleSpan> m_spans;
    std::vector<fleet::Diagnostic> m_errors;
};

} // namespace updraft::fleet_ui

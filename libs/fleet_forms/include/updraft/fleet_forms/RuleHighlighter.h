// +--------------------------------------------------------------------------------------------------+
// | File:        RuleHighlighter.h                                                                   |
// | Description: Colours the rule language from the schema: keywords, the object and field of a      |
// |              path, operators, values and units, and underlines what the strict parser refuses.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RuleSpan.h"
#include "updraft/fleet_forms/RuleToken.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/Token.h"

#include <QList>
#include <QMap>
#include <QPalette>
#include <QString>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QTextDocument>

#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

// Colours the rule language from the schema: keywords, the object and field of a path, operators, values and units, and
// underlines what the strict parser refuses. The parse runs once per document revision, not once per line.
class UPDRAFT_FLEET_FORMS_EXPORT RuleHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit RuleHighlighter(QTextDocument* doc);
    void setDark(bool dark); // for a Qt Quick text, which does not follow the application's palette
    static QList<RuleSpan> classify(const QString& text);
    const std::vector<fleet::Diagnostic>& diagnostics();
    QTextCharFormat formatFor(RuleToken kind) const;

protected:
    void highlightBlock(const QString& line) override;

private:
    struct TokenLook
    {
        const char* light;
        const char* dark;
        bool bold;
        bool italic;
    };

    static const QMap<RuleToken, TokenLook>& looks();
    static bool isUnitWord(const std::string& w);
    static void pathSpans(const fleet::Token& t, QList<RuleSpan>* out);
    static void wordSpans(const fleet::Token& word, const fleet::Token* before,
                          const std::vector<std::string>& keywords, QList<RuleSpan>* out);

    void analyze();
    QPalette palette() const;
    std::optional<bool> m_dark;
    bool m_stale = true;
    bool m_repainting = false;
    QList<RuleSpan> m_spans;
    std::vector<fleet::Diagnostic> m_errors;
};

} // namespace updraft::fleet_ui

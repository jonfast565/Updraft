// +--------------------------------------------------------------------------------------------------+
// | File:        RuleDocument.h                                                                      |
// | Description: The rule language in a Qt Quick text area: colours, errors underlined, and what the |
// |              grammar allows next, as one types or with Ctrl+Space.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/rule_lang/Completion.h"
#include "updraft/fleet_forms/RuleHighlighter.h"

#include <QQuickItem>
#include <QTextDocument>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// The rule language in a Qt Quick text area: colours, errors underlined, and what the grammar allows next, as one types
// or with Ctrl+Space. The area draws the text; RuleHighlighter and fleet::RuleCompletion know the language.
class UPDRAFT_FLEET_FORMS_EXPORT RuleDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* area READ area WRITE setArea NOTIFY areaChanged FINAL)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged FINAL)
    Q_PROPERTY(bool onlyCondition MEMBER m_onlyCondition NOTIFY areaChanged FINAL) // no rule around it
    Q_PROPERTY(QStringList words READ words NOTIFY wordsChanged FINAL)             // on offer
    Q_PROPERTY(int choice READ choice NOTIFY wordsChanged FINAL)
public:
    explicit RuleDocument(QObject* parent = nullptr)
        : QObject(parent)
    {}

    QQuickItem* area() const { return m_area; }

    void setArea(QQuickItem* area);

    bool dark() const { return m_dark; }

    void setDark(bool d);

    QStringList words() const { return m_words; }

    int choice() const { return m_choice; }

    RuleHighlighter* highlighter() const { return m_highlighter; }

    Q_INVOKABLE bool key(int key, int modifiers); // whether it was one of ours
    Q_INVOKABLE void take(const QString& word);

    Q_INVOKABLE void dismiss() { offer({}); }

signals:
    void areaChanged();
    void darkChanged();
    void wordsChanged();

private slots:
    void follow(); // the cursor moved

private:
    void typed(int position, int removed, int added);
    void choose(int i);
    void offer(const QStringList& words);
    fleet::Completion completion(int position) const;
    int cursor() const;
    QQuickItem* m_area = nullptr;
    QTextDocument* m_doc = nullptr;
    RuleHighlighter* m_highlighter = nullptr;
    QStringList m_words;
    int m_choice = 0;
    bool m_dark = false;
    bool m_onlyCondition = false;
};

} // namespace updraft::fleet_ui

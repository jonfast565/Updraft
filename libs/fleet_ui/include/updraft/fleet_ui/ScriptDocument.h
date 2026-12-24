#pragma once
#include "updraft/code_edit/ScriptEditing.h"
#include "updraft/code_edit/ScriptHighlighter.h"
#include "updraft/fleet_ui/Export.h"

#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QTextDocument>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

using code_edit::ScriptEditing;
using code_edit::ScriptHighlighter;

// The script in a Qt Quick text area: colours, keys, completion, brackets, find and replace. The area draws the text; what
// editing means is ScriptEditing's.
class UPDRAFT_FLEET_UI_EXPORT ScriptDocument : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *area READ area WRITE setArea NOTIFY areaChanged FINAL)
    Q_PROPERTY(QString interpreter READ interpreter WRITE setInterpreter NOTIFY interpreterChanged FINAL)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged FINAL)
    Q_PROPERTY(int lines READ lines NOTIFY linesChanged FINAL)
    Q_PROPERTY(int line READ line NOTIFY moved FINAL)                  // of the cursor, from 1
    Q_PROPERTY(int bracket READ bracket NOTIFY moved FINAL)            // the one beside the cursor and its other half; -1
    Q_PROPERTY(int partner READ partner NOTIFY moved FINAL)
    Q_PROPERTY(QStringList words READ words NOTIFY wordsChanged FINAL) // completions on offer
    Q_PROPERTY(int choice READ choice WRITE setChoice NOTIFY wordsChanged FINAL)
public:
    explicit ScriptDocument(QObject *parent = nullptr) : QObject(parent) {}
    QQuickItem *area() const { return m_area; }
    void setArea(QQuickItem *area);
    QTextDocument *document() const { return m_doc; }
    QString interpreter() const { return m_interpreter; }
    void setInterpreter(const QString &i);
    bool dark() const { return m_dark; }
    void setDark(bool d);
    void setIndent(int width, bool tabs) { m_indent = {width, tabs}; }
    const ScriptEditing::Indent &indent() const { return m_indent; }
    int lines() const { return m_doc ? m_doc->blockCount() : 1; }
    int line() const;
    int bracket() const { return m_brackets.first; }
    int partner() const { return m_brackets.second; }
    QStringList words() const { return m_words; }
    int choice() const { return m_choice; }
    void setChoice(int i);
    QTextCursor cursor() const;
    void setCursor(const QTextCursor &c);
    Q_INVOKABLE void setText(const QString &text);                               // a new script: nothing to undo

    Q_INVOKABLE bool key(int key, int modifiers);                      // whether it was one of ours
    Q_INVOKABLE void toggleComment();
    Q_INVOKABLE void goToLine(int line);
    Q_INVOKABLE void complete();
    Q_INVOKABLE void take(const QString &word);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE QString find(const QString &what, bool backwards, bool matchCase, bool fromHere);   // what to say about it
    Q_INVOKABLE QString replaceOne(const QString &what, const QString &with, bool matchCase);
    Q_INVOKABLE QString replaceAll(const QString &what, const QString &with, bool matchCase);

signals:
    void areaChanged();
    void interpreterChanged();
    void darkChanged();
    void linesChanged();
    void moved();
    void wordsChanged();
    void leave(bool forward);                                          // F6: on to the next part of the window

private slots:
    void follow();                                                     // the cursor is elsewhere or the text another

private:
    bool choosing(int key);
    code_edit::CodeLanguage::Completions completions() const;
    void offer(const QStringList &words);
    QQuickItem *m_area = nullptr;
    QTextDocument *m_doc = nullptr;
    ScriptHighlighter *m_highlighter = nullptr;
    QString m_interpreter;
    bool m_dark = false;
    ScriptEditing::Indent m_indent;
    std::pair<int, int> m_brackets{-1, -1};
    QStringList m_words;
    int m_choice = 0;
};

// The numbers beside it, for the lines that are in sight.
class UPDRAFT_FLEET_UI_EXPORT LineNumbers : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(updraft::fleet_ui::ScriptDocument *script READ script WRITE setScript NOTIFY changed FINAL)
    Q_PROPERTY(double offset MEMBER m_offset NOTIFY changed FINAL)     // how far the text is scrolled
    Q_PROPERTY(QFont font MEMBER m_font NOTIFY changed FINAL)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed FINAL)
    Q_PROPERTY(QColor strong MEMBER m_strong NOTIFY changed FINAL)     // of the cursor's line
public:
    explicit LineNumbers(QQuickItem *parent = nullptr);
    ScriptDocument *script() const { return m_script; }
    void setScript(ScriptDocument *s);
    void paint(QPainter *p) override;
signals:
    void changed();
private:
    int firstAt(double y) const;
    ScriptDocument *m_script = nullptr;
    double m_offset = 0;
    QFont m_font;
    QColor m_color, m_strong;
};

} // namespace updraft::fleet_ui

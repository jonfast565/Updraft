#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ScriptHighlighter.h"

#include <QCheckBox>
#include <QCompleter>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>

#include <functional>

namespace updraft::fleet_ui {

// The text of a script being written: line numbers, the current line, matching brackets, indenting, commenting out,
// completion of the language's own words, zoom. It holds text and changes nothing by itself.
class UPDRAFT_FLEET_UI_EXPORT ScriptEdit : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit ScriptEdit(QWidget *parent = nullptr);
    void setInterpreter(const QString &interpreter);
    QString interpreter() const { return m_highlighter->interpreter(); }
    void setIndent(int width, bool tabs);
    int indentWidth() const { return m_width; }
    bool indentsWithTabs() const { return m_tabs; }
    ScriptHighlighter *highlighter() const { return m_highlighter; }

    void indentSelection();
    void unindentSelection();
    void toggleComment();
    void goToLine(int line);              // from 1
    int matchingBracket(int position) const;   // of the bracket at `position`; -1 without one
    void complete();                      // the words that go on from what is typed
    void resetZoom();
    int gutterWidth() const;

    // The next (or previous) place of `what`, going round at the end; false when there is none.
    bool findText(const QString &what, bool backwards, bool matchCase, bool fromHere = false);
    int replaceAll(const QString &what, const QString &with, bool matchCase);
    int count(const QString &what, bool matchCase) const;

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;

private:
    class Gutter;
    void paintGutter(QPaintEvent *e);
    void updateGutter();
    void markLineAndBrackets();
    void newLine();
    QString indentText() const { return m_tabs ? QStringLiteral("\t") : QString(m_width, u' '); }
    void forSelectedLines(const std::function<void(QTextCursor &line)> &change);
    QString wordBefore() const;
    static QChar partner(QChar c, int *direction);

    ScriptHighlighter *m_highlighter;
    Gutter *m_gutter;
    QCompleter *m_completer;
    int m_width = 4;
    bool m_tabs = false;
    qreal m_baseSize;
};

// Find and replace, under the editor. Escape closes it and gives the text the focus back.
class UPDRAFT_FLEET_UI_EXPORT ScriptFindBar : public QFrame {
    Q_OBJECT
public:
    explicit ScriptFindBar(ScriptEdit *edit, QWidget *parent = nullptr);
    void open(bool replace);
    QLineEdit *findEdit() const { return m_find; }
    QLineEdit *replaceEdit() const { return m_replace; }
    QCheckBox *caseBox() const { return m_case; }
    QPushButton *nextButton() const { return m_next; }
    QPushButton *previousButton() const { return m_previous; }
    QPushButton *replaceButton() const { return m_one; }
    QPushButton *replaceAllButton() const { return m_all; }
    QLabel *status() const { return m_status; }

protected:
    void keyPressEvent(QKeyEvent *e) override;

private:
    void find(bool backwards, bool fromHere = false);
    void replaceOne();
    void replaceEvery();
    ScriptEdit *m_edit;
    QLineEdit *m_find, *m_replace;
    QCheckBox *m_case;
    QPushButton *m_next, *m_previous, *m_one, *m_all, *m_close;
    QLabel *m_status;
};

} // namespace updraft::fleet_ui

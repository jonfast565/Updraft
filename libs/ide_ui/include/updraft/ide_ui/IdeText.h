// +--------------------------------------------------------------------------------------------------+
// | File:        IdeText.h                                                                           |
// | Description: The script that is open: in a document of its own, or in the editor's once there is |
// |              one.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/ScriptDocument.h"
#include "updraft/ide_ui/Export.h"
#include "updraft/uds/FormSource.h"

#include <QPointer>
#include <QTextCursor>
#include <QTextDocument>

namespace updraft::ide_ui
{

// The script that is open: in a document of its own, or in the editor's once there is one.
class UPDRAFT_IDE_UI_EXPORT IdeText : public QObject
{
    Q_OBJECT
public:
    explicit IdeText(QObject* parent = nullptr);
    void showIn(code_edit::ScriptDocument* editor); // takes what it holds along

    code_edit::ScriptDocument* editor() const { return m_editor; }

    QString text() const { return document().toPlainText(); }

    void setText(const QString& text);                           // another script: nothing to undo
    void apply(const std::vector<uds::FormSource::Edit>& edits); // one step to undo

    void undo() { step(false); }

    void redo() { step(true); }

    const QTextDocument& document() const { return *doc(); }

    int line() const { return cursor().blockNumber() + 1; }

    int column() const { return cursor().positionInBlock() + 1; }

    void moveTo(int line); // without the keyboard

    bool modified() const { return document().isModified(); }

    void setModified(bool on) { doc()->setModified(on); }

signals:
    void edited();
    void moved();
    void modifiedChanged();

private:
    QTextDocument* doc() const { return m_editor && m_editor->document() ? m_editor->document() : m_own; }

    QTextCursor cursor() const { return m_editor && m_editor->document() ? m_editor->cursor() : m_cursor; }

    void setCursor(const QTextCursor& c);
    void follow(QTextDocument* doc);
    void step(bool forward);
    QTextDocument* m_own;
    QTextCursor m_cursor; // in m_own
    QPointer<code_edit::ScriptDocument> m_editor;
};

} // namespace updraft::ide_ui

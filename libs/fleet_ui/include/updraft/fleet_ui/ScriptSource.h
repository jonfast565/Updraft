#pragma once
#include "updraft/code_edit/ScriptText.h"
#include "updraft/fleet/ScriptLint.h"
#include "updraft/code_edit/ScriptDocument.h"
#include "updraft/fleet_ui/ScriptDrafts.h"
#include "updraft/ui_style/Theme.h"

#include <QPointer>
#include <QTimer>
#include <QVariantMap>

#include <functional>

namespace updraft::fleet_ui {

// The script being written in the Qt Quick editor: its text with language, line ends and indentation, the file it is saved
// in, its draft, and the question about unsaved text. Whatever would replace the text waits for that answer.
class UPDRAFT_FLEET_UI_EXPORT ScriptSource : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ScriptEditorDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)              // the file's name, or "Untitled"
    Q_PROPERTY(bool modified READ modified NOTIFY changed FINAL)
    Q_PROPERTY(QString origin READ origin NOTIFY changed FINAL)            // where the text came from, "" for typed here
    Q_PROPERTY(QStringList languages READ languages CONSTANT FINAL)
    Q_PROPERTY(int language READ language WRITE setLanguage NOTIFY changed FINAL)
    Q_PROPERTY(QStringList lineEnds READ lineEnds CONSTANT FINAL)
    Q_PROPERTY(int lineEnd READ lineEnd WRITE setLineEnd NOTIFY changed FINAL)
    Q_PROPERTY(QStringList indents READ indents CONSTANT FINAL)
    Q_PROPERTY(int indent READ indent WRITE setIndent NOTIFY changed FINAL)
    Q_PROPERTY(QStringList templates READ templates NOTIFY changed FINAL)  // of the language
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged FINAL) // name, folder, path
    Q_PROPERTY(QString position READ position NOTIFY moved FINAL)
public:
    using Eol = code_edit::ScriptText::Eol;
    enum Unsaved { Save, Discard, Cancel };
    Q_ENUM(Unsaved)
    using AskPath = std::function<QString(const QString &now)>;            // "" = cancelled

    explicit ScriptSource(const QString &draftsDir, QObject *parent = nullptr);
    Q_INVOKABLE void attach(updraft::code_edit::ScriptDocument *document);  // the text area's; once, before anything else
    code_edit::ScriptDocument *document() const { return m_document; }
    ScriptDrafts &drafts() { return m_drafts; }
    void setAskOpen(AskPath ask) { m_askOpen = std::move(ask); }
    void setAskSave(AskPath ask) { m_askSave = std::move(ask); }

    void whenFree(std::function<void()> then);                             // at once, or after the question about unsaved text
    void newScript(const QString &interpreter, const std::string &body = {});
    QString openFile(const QString &path);                                 // "" when opened, else why not
    QString openText(const QString &interpreter, const QByteArray &body, const QString &origin);
    bool saveTo(const QString &path);

    QByteArray body() const;                                               // what is signed
    QString interpreter() const { return m_interpreter; }
    void setInterpreter(const QString &interpreter);
    Eol eol() const { return m_eol; }
    QString path() const { return m_path; }
    QString name() const;                                                  // the file's, "" for none

    QString title() const;
    bool modified() const { return m_document && m_document->document()->isModified(); }
    QString origin() const;
    static QStringList languages();
    int language() const;
    void setLanguage(int i);
    static QStringList lineEnds() { return {code_edit::ScriptText::eolName(Eol::Lf), code_edit::ScriptText::eolName(Eol::Crlf)}; }
    int lineEnd() const { return m_eol == Eol::Crlf; }
    void setLineEnd(int i);
    static QStringList indents() { return {tr("4 spaces"), tr("2 spaces"), tr("8 spaces"), tr("Tabs")}; }
    int indent() const { return m_indent; }
    void setIndent(int i);
    QStringList templates() const;
    QVariantList recent() const;
    QString position() const;

    Q_INVOKABLE void startNew();
    Q_INVOKABLE void startFrom(int which);                                 // a template
    Q_INVOKABLE void open();
    Q_INVOKABLE void openRecent(const QString &path);
    Q_INVOKABLE bool save();                                               // asks for a name when there is none
    Q_INVOKABLE bool saveAs();
    Q_INVOKABLE void answer(int unsaved);                                  // to unsavedAsked
    Q_INVOKABLE bool mayClose();                                           // false: it asks first, and closeNow() may follow

signals:
    void changed();
    void edited();                                                         // the bytes, or the language, are others now
    void replaced();                                                       // by another script
    void moved();
    void recentChanged();
    void said(const QString &text, updraft::ui_style::Tone tone);
    void unsavedAsked();
    void closeNow();

private:
    struct Content { QString text, interpreter, path, origin; Eol eol = Eol::Lf; bool bom = false; };
    void put(const Content &c);
    void recover();
    void keepDraft();
    void dropDraft();
    void onEdited();
    void tell(const QString &problem);
    static Eol usualEol(const QString &interpreter);
    ScriptDrafts m_drafts;
    QPointer<code_edit::ScriptDocument> m_document;
    QString m_interpreter = QStringLiteral("bash"), m_path, m_origin;
    Eol m_eol = Eol::Lf;
    int m_indent = 0;
    bool m_bom = false, m_putting = false;
    AskPath m_askOpen, m_askSave;
    std::function<void()> m_then;
    QTimer m_draftSoon;
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ResultsView.h"
#include "updraft/fleet_ui/ScriptDrafts.h"
#include "updraft/code_edit/ScriptEdit.h"
#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/fleet_ui/ScriptRun.h"
#include "updraft/code_edit/ScriptText.h"

#include <QMainWindow>
#include <QMenu>
#include <QTabWidget>
#include <QTimer>

namespace updraft::fleet_ui {

using code_edit::ScriptEdit;
using code_edit::ScriptFindBar;
using code_edit::ScriptText;

// The script editor: the text with its language, who to run it on, and what came of it. It writes files and drafts; it
// signs and sends nothing itself, it only asks (ScriptDesk does that).
class UPDRAFT_FLEET_UI_EXPORT ScriptEditorWindow : public QMainWindow {
    Q_OBJECT
public:
    enum BottomTab { WarningsTab, LiveTab, ResultsTab };
    enum class Unsaved { Save, Discard, Cancel };
    using AskUnsaved = std::function<Unsaved()>;

    explicit ScriptEditorWindow(const QString &draftsDir, QWidget *parent = nullptr);

    void newScript(const QString &interpreter, const std::string &body = {});
    QString openFile(const QString &path);          // "" when opened, else why not
    // A script from elsewhere, with where it came from said above it for as long as it is here.
    QString openText(const QString &interpreter, const QByteArray &body, const QString &origin);
    bool save();                                    // asks for a name when there is none
    bool saveTo(const QString &path);
    bool mayReplace();                              // asks about unsaved changes; true when the text may go
    void setAskUnsaved(AskUnsaved ask) { m_ask = std::move(ask); }   // tests answer for the person

    QByteArray body() const { return ScriptText::bytes(*m_edit->document(), eol()); }   // what is signed
    QString interpreter() const { return m_language->currentData().toString(); }
    void setInterpreter(const QString &interpreter);
    ScriptText::Eol eol() const { return ScriptText::Eol(m_eol->currentData().toInt()); }
    QString path() const { return m_path; }
    // The script and its targets as they are now; nullopt and *why when it can't be sent.
    std::optional<ScriptRunRequest> request(QString *why) const;
    // How full a command with this script, these arguments and these targets is, in percent of what fits.
    int fullness() const;
    std::vector<fleet::ScriptWarning> warnings() const;
    void checkSyntax();
    void setRunAgain(const QString &where);         // "" = nothing to run again
    void setCanStage(bool can) { m_stage->setVisible(can); }
    void say(const QString &text);                  // a line under the editor
    void showSent(const QString &text);             // the same, and the live output comes to the front

    ScriptEdit *edit() const { return m_edit; }
    ScriptFindBar *findBar() const { return m_find; }
    ScriptTargetPanel *targets() const { return m_targets; }
    QComboBox *languageBox() const { return m_language; }
    QComboBox *eolBox() const { return m_eol; }
    QComboBox *indentBox() const { return m_indent; }
    QLabel *origin() const { return m_origin; }
    QLabel *status() const { return m_status; }
    QLabel *sizeLabel() const { return m_size; }
    QLabel *syntaxLabel() const { return m_syntax; }
    QListWidget *warningList() const { return m_warnings; }
    QTabWidget *bottom() const { return m_bottom; }
    ScriptOutputView *live() const { return m_live; }
    ResultsView *results() const { return m_results; }
    QPushButton *runButton() const { return m_run; }
    QPushButton *runAgainButton() const { return m_again; }
    QPushButton *stageButton() const { return m_stage; }
    QPushButton *stopButton() const { return m_stop; }
    QPushButton *stopAllButton() const { return m_stopAll; }
    QMenu *recentMenu() const { return m_recent; }
    ScriptDrafts &drafts() { return m_drafts; }

signals:
    void runRequested();
    void runAgainRequested();
    void stageRequested();
    void stopRequested(bool everywhere);

protected:
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    void buildMenus();
    QWidget *buildEditor();
    QWidget *buildBottom();
    void setContent(const QString &text, const QString &interpreter, ScriptText::Eol eol, const QString &path, const QString &origin);
    void chooseOpen();
    bool chooseSave();
    void fillRecent();
    void fillTemplates();
    void askRecover();
    void onChanged();
    void refresh();                                 // the warnings, the size and the position
    void showOrigin();
    void updateStop();
    void goToLineDialog();
    void keepDraft();
    void title();

    ScriptDrafts m_drafts;
    ScriptEdit *m_edit;
    ScriptFindBar *m_find;
    ScriptTargetPanel *m_targets;
    QComboBox *m_language, *m_eol, *m_indent;
    QLabel *m_origin, *m_status, *m_size, *m_syntax;
    QListWidget *m_warnings;
    QTabWidget *m_bottom;
    ScriptOutputView *m_live;
    ResultsView *m_results;
    QPushButton *m_run, *m_again, *m_stage, *m_check, *m_stop, *m_stopAll;
    QMenu *m_recent = nullptr, *m_templates = nullptr;
    QString m_path, m_originText;
    bool m_bom = false, m_setting = false;
    AskUnsaved m_ask;
    BackgroundJob m_checking{this};
    QTimer m_soon, m_draftSoon;
};

} // namespace updraft::fleet_ui

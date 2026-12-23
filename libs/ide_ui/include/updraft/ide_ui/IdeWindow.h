#pragma once
#include "updraft/code_edit/ScriptEdit.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/ide_ui/Export.h"
#include "updraft/ide_ui/FormDesigner.h"
#include "updraft/ide_ui/RequirementsPanel.h"
#include "updraft/ide_ui/ScriptBuild.h"
#include "updraft/ui_style/BackgroundJob.h"

#include <QListWidget>
#include <QMainWindow>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>

#include <functional>
#include <memory>

class QSettings;
namespace updraft::base { class ScratchDir; }
namespace updraft::setup { class SetupSession; }
namespace updraft::setup_ui { class SetupWizard; }

namespace updraft::ide_ui {

// Writing an installer: the script, its custom pages as forms, what is wrong with it, a preview of its wizard and a build.
// The script is the only source; the forms read and change its text.
class UPDRAFT_IDE_UI_EXPORT IdeWindow : public QMainWindow {
    Q_OBJECT
public:
    enum class Unsaved { Save, Discard, Cancel };

    explicit IdeWindow(QSettings *settings = nullptr, QWidget *parent = nullptr);   // `settings` has to outlive it
    ~IdeWindow() override;

    void newScript();
    QString openFile(const QString &path);   // "" when opened, else why not
    bool save();
    bool saveTo(const QString &path);
    bool mayReplace();                       // asks about unsaved changes; true when the text may go
    void setAskUnsaved(std::function<Unsaved()> ask) { m_ask = std::move(ask); }   // tests answer for the person

    void check();                            // now, not when typing stops
    setup_ui::SetupWizard *preview();        // nullptr when the script has problems
    void askBuild();
    void build(const QString &payload, const QString &platform, const QString &folder);
    bool building() const { return m_job.running(); }

    QString path() const { return m_path; }
    code_edit::ScriptEdit *edit() const { return m_edit; }
    code_edit::ScriptFindBar *findBar() const { return m_find; }
    FormDesigner *designer() const { return m_designer; }
    RequirementsPanel *requirements() const { return m_requirements; }
    QTabWidget *tabs() const { return m_tabs; }
    QListWidget *problems() const { return m_problems; }
    QLabel *problemCount() const { return m_count; }
    QLabel *message() const { return m_message; }
    QPushButton *previewButton() const { return m_preview; }
    QPushButton *buildButton() const { return m_build; }

signals:
    void built(const QString &file);         // "" when it didn't work

protected:
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    struct Preview;
    void buildMenus();
    QWidget *buildBar();
    QWidget *buildBottom();
    void setContent(const code_edit::ScriptText::Loaded &loaded, const QString &path);
    void chooseOpen();
    bool chooseSave();
    void commit();                           // what is typed in a form and was not left yet
    void follow(int line);                   // the forms show what is at a line of the script
    void moveTo(int line);
    void apply(const std::vector<uds::FormSource::Edit> &edits);
    void showDiagnostics(const std::vector<uds::Diagnostic> &found);
    void goToProblem(QListWidgetItem *item);
    void say(const QString &text, ui_style::Tone tone, const QString &reveal = {});
    void title();
    ScriptBuild::Script script() const;
    QString payload() const;                 // chosen for this script before, or a folder "payload" beside it
    void remember(const QString &payload);

    QSettings *m_settings;
    code_edit::ScriptEdit *m_edit;
    code_edit::ScriptFindBar *m_find;
    FormDesigner *m_designer;
    RequirementsPanel *m_requirements;
    QTabWidget *m_tabs;
    QSplitter *m_split = nullptr;            // the script over its problems
    QListWidget *m_problems;
    QLabel *m_count, *m_position, *m_message;
    QFrame *m_messageFrame;
    QPushButton *m_preview, *m_build, *m_reveal;
    QString m_path, m_madeFile, m_payload;
    code_edit::ScriptText::Eol m_eol = code_edit::ScriptText::Eol::Lf;
    bool m_bom = false, m_following = false;
    std::function<Unsaved()> m_ask;
    QTimer m_soon;
    ui_style::BackgroundJob m_job{this};
    std::unique_ptr<Preview> m_shown;
};

} // namespace updraft::ide_ui

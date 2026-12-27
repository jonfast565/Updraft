// +--------------------------------------------------------------------------------------------------+
// | File:        IdeDesk.h                                                                           |
// | Description: One installer being written, without a window: the script and its file, what is     |
// |              wrong with it, its forms, a preview and a build.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/ScriptText.h"
#include "updraft/ide_ui/BuildForm.h"
#include "updraft/ide_ui/IdeText.h"
#include "updraft/ide_ui/NeedsForm.h"
#include "updraft/ide_ui/PagesDesk.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/ui_style/BackgroundJob.h"
#include "updraft/ui_style/Theme.h"

#include <QTimer>
#include <QUrl>

#include <memory>
#include <set>

class QSettings;

namespace updraft::ide_ui
{

// One installer being written, without a window: the script and its file, what is wrong with it, its forms, a preview
// and a build. The script is the only source; the forms read and change its text.
class UPDRAFT_IDE_UI_EXPORT IdeDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by IdeTabs")
    Q_PROPERTY(updraft::ide_ui::PagesDesk* pages READ pages CONSTANT FINAL)
    Q_PROPERTY(updraft::ide_ui::NeedsForm* needs READ needs CONSTANT FINAL)
    Q_PROPERTY(updraft::ide_ui::BuildForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(Place place READ place NOTIFY placeChanged FINAL)
    Q_PROPERTY(QString path READ path NOTIFY fileChanged FINAL) // "": not saved yet
    Q_PROPERTY(QString name READ name NOTIFY fileChanged FINAL) // "installer.uds"
    Q_PROPERTY(QString folder READ folder NOTIFY fileChanged FINAL)
    Q_PROPERTY(bool modified READ modified NOTIFY fileChanged FINAL)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY checked FINAL) // {text, tone, line}; line 0: in another file
    Q_PROPERTY(QString count READ count NOTIFY checked FINAL)            // "2 problems, 1 warning"
    Q_PROPERTY(int countTone READ countTone NOTIFY checked FINAL)
    Q_PROPERTY(QString position READ position NOTIFY moved FINAL)
    Q_PROPERTY(bool formHere READ formHere NOTIFY moved FINAL) // the line belongs to a form
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL)
    Q_PROPERTY(int messageTone READ messageTone NOTIFY messageChanged FINAL)
    Q_PROPERTY(bool canShow READ canShow NOTIFY messageChanged FINAL) // what was built, where it is
    Q_PROPERTY(bool building READ building NOTIFY progressChanged FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL) // below 0 when nobody can tell
    Q_PROPERTY(bool stoppable READ stoppable NOTIFY progressChanged FINAL)
public:
    enum Place
    {
        Script,
        Pages,
        Needs
    };
    Q_ENUM(Place)

    enum Unsaved
    {
        Save,
        Discard,
        Cancel
    };
    Q_ENUM(Unsaved)
    explicit IdeDesk(QSettings* settings = nullptr, QObject* parent = nullptr); // `settings` has to outlive it
    ~IdeDesk() override;

    void setAsk(FileAsk::Ask ask)
    {
        m_ask = ask;
        m_form.setAsk(std::move(ask));
    } // tests answer for the person

    void setTaken(std::function<bool(const QString& path)> taken)
    {
        m_taken = std::move(taken);
    } // another tab has that file

    void setShow(std::function<void(const QUrl&)> show) { m_show = std::move(show); }

    QString load(const QString& path); // in place of what is here; "" when opened, else why not
    bool outdated() const;             // the file has changed, and nothing here would be lost by reading it again

    void tell(const QString& problem) { say(problem, ui_style::Tone::Danger); }

    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs();
    Q_INVOKABLE bool mayClose(); // false: it asks, and freed() follows if it may
    Q_INVOKABLE void answerUnsaved(int answer);

    QString path() const { return m_path; }

    QString name() const;
    QString folder() const;

    bool modified() const { return m_text.modified(); }

    Q_INVOKABLE void attach(updraft::code_edit::ScriptDocument* editor);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE QString lineProblem(const QString& line) const; // of a line to go to
    Q_INVOKABLE void goToLine(int line);

    IdeText* text() { return &m_text; }

    void check(); // now, not when typing stops

    QVariantList problems() const { return m_problems; }

    QString count() const { return m_count; }

    int countTone() const { return m_countTone; }

    QString position() const { return tr("Line %1, column %2").arg(m_text.line()).arg(m_text.column()); }

    PagesDesk* pages() { return &m_pages; }

    NeedsForm* needs() { return &m_needs; }

    BuildForm* form() { return &m_form; }

    Place place() const { return m_place; }

    bool formHere() const { return m_pages.pageAt(m_text.line()) >= 0 || m_needs.hasLine(m_text.line()); }

    Q_INVOKABLE void showScript();
    Q_INVOKABLE void showPage(int page);
    Q_INVOKABLE void showNeeds();
    Q_INVOKABLE void openForm(); // of the line the cursor is in
    Q_INVOKABLE void addPage();

    Q_INVOKABLE void preview();
    setup::SetupSession* session() const; // of the preview
    Q_INVOKABLE void askBuild();
    Q_INVOKABLE void build(bool replace = false); // what the form says
    Q_INVOKABLE void stop();

    Q_INVOKABLE void show() const
    {
        if (canShow())
        {
            m_show(QUrl::fromLocalFile(m_madeIn));
        }
    }

    Q_INVOKABLE void dismiss() { say({}); }

    bool building() const { return m_job.running(); }

    double progress() const { return m_progress; }

    bool stoppable() const { return m_stoppable; }

    QString message() const { return m_message; }

    int messageTone() const { return int(m_tone); }

    bool canShow() const { return !m_message.isEmpty() && !m_madeIn.isEmpty(); }

signals:
    void placeChanged();
    void fileChanged();
    void checked();
    void moved();
    void messageChanged();
    void progressChanged();
    void unsavedAsked();
    void freed();                       // the changes are saved or given up
    void fileUsed(const QString& path); // opened or saved
    void scriptWanted();                // the editor gets the keyboard
    void buildAsked();                  // the form is filled
    void replaceAsked(const QString& file);
    void previewMade();
    void previewEnding();            // its session goes
    void built(const QString& file); // "" when it didn't work or was stopped

private:
    struct Preview;

    static QString q(const std::string& s);

    bool saveTo(const QString& path);
    QByteArray bytes() const; // of the file
    void start();             // from the template
    void setContent(const code_edit::ScriptText::Loaded& loaded, const QString& path);
    void commit(); // what is typed in a form and was not left yet
    void go(Place place);
    void apply(const std::vector<uds::FormSource::Edit>& edits);
    QString judge(const uds::FormSource::Change& change) const; // what the compiler would have against it, too
    void showDiagnostics(const std::vector<uds::Diagnostic>& found);
    void say(const QString& text, ui_style::Tone tone = ui_style::Tone::Neutral, const QString& madeIn = {});
    void setProgress(double progress);
    void finish(const ScriptBuild::Made& made, const QString& file);
    ScriptBuild::Script script() const;
    QString payload() const; // chosen for this script before, or a folder "payload" beside it
    void remember(const QString& payload);

    QSettings* m_settings;
    FileAsk::Ask m_ask;
    std::function<void(const QUrl&)> m_show;
    std::function<bool(const QString&)> m_taken;
    IdeText m_text;
    PagesDesk m_pages;
    NeedsForm m_needs;
    BuildForm m_form;
    Place m_place = Script;
    QString m_path;
    QString m_payload;
    QString m_count;
    QString m_message;
    QString m_madeIn;
    code_edit::ScriptText::Eol m_eol = code_edit::ScriptText::Eol::Lf;
    bool m_bom = false;
    bool m_asking = false;
    bool m_stoppable = false;
    bool m_ended = false;
    int m_countTone = 0;
    double m_progress = -1;
    ui_style::Tone m_tone = ui_style::Tone::Neutral;
    QVariantList m_problems;
    std::set<std::string> m_errors; // what is wrong already is not a change's fault
    QTimer m_soon;
    std::unique_ptr<Preview> m_preview;
    ui_style::BackgroundJob m_job; // last: its thread uses the rest
};

} // namespace updraft::ide_ui

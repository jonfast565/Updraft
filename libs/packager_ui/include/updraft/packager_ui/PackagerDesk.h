// +--------------------------------------------------------------------------------------------------+
// | File:        PackagerDesk.h                                                                      |
// | Description: The packager without a window: a file of any kind goes in, what matters for it is   |
// |              asked, and a package or a signed release comes out.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager_ui/Maker.h"
#include "updraft/packager_ui/OutputModel.h"
#include "updraft/packager_ui/RecipeModel.h"
#include "updraft/ui_style/BackgroundJob.h"
#include "updraft/ui_style/Theme.h"

#include <QList>
#include <QThreadPool>
#include <QUrl>

class QSettings;

namespace updraft::packager_ui
{

// The packager without a window: a file of any kind goes in, what matters for it is asked, and a package or a signed
// release comes out. PackagerPane.qml shows it, in the app's window or as a page of the console.
class UPDRAFT_PACKAGER_UI_EXPORT PackagerDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by whatever shows it")
    Q_PROPERTY(updraft::packager_ui::RecipeModel* recipe READ recipe CONSTANT FINAL)
    Q_PROPERTY(updraft::packager_ui::OutputModel* output READ output CONSTANT FINAL)
    Q_PROPERTY(Stage stage READ stage NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString what READ what NOTIFY changed FINAL)                // "Windows program"
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)              // the file, who made it and who signed it
    Q_PROPERTY(QString notes READ notes NOTIFY changed FINAL)              // what was noticed in it, a line each
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)                // of the main button
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)            // why that is off; "" when it can be made
    Q_PROPERTY(QString destination READ destination NOTIFY changed FINAL)  // where the result will be
    Q_PROPERTY(QString step READ step NOTIFY progressChanged FINAL)        // while it works
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL) // of that step; below 0 when nobody can tell
    Q_PROPERTY(bool stoppable READ stoppable NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL) // how it went, or why it can't be packaged
    Q_PROPERTY(int messageTone READ messageTone NOTIFY messageChanged FINAL)
    Q_PROPERTY(bool canShow READ canShow NOTIFY messageChanged FINAL) // what was made, where it is
    Q_PROPERTY(bool canRollOut READ canRollOut NOTIFY messageChanged FINAL)
    Q_PROPERTY(QString question READ question NOTIFY asked FINAL)
    Q_PROPERTY(QString questionWords READ questionWords NOTIFY asked FINAL)
    Q_PROPERTY(QString questionVerb READ questionVerb NOTIFY asked FINAL)
public:
    enum Stage
    {
        Waiting,
        Looking,
        Filling,
        Making
    };
    Q_ENUM(Stage)
    explicit PackagerDesk(QObject* parent = nullptr);
    ~PackagerDesk() override;

    void setSettings(QSettings* settings); // remembers folders between runs; it has to outlive this

    void offerRollouts() { m_rollouts = true; } // "Start rollout…" after a release, where there is a console to do it

    void setGitHub(const std::string& api); // tests: a stand-in
    void setPick(PathPicker::Ask pick);     // tests: answers for the person

    void setShow(std::function<void(const QUrl&)> show) { m_show = std::move(show); }

    Q_INVOKABLE void refresh() { m_output.refresh(); } // when it is shown again: keys are saved elsewhere too

    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE void chooseFolder();
    Q_INVOKABLE bool takes(const QList<QUrl>& dragged) const;
    Q_INVOKABLE void drop(const QList<QUrl>& dragged); // one of them
    Q_INVOKABLE void open(const QString& path);        // looks at a file or folder; one that was open is put away
    Q_INVOKABLE void startOver();
    Q_INVOKABLE void make();
    Q_INVOKABLE void answer(bool yes); // to the question
    Q_INVOKABLE void stop();

    Q_INVOKABLE void dismiss() { say({}); }

    Q_INVOKABLE void show() const
    {
        if (canShow())
        {
            m_show(m_made.at);
        }
    }

    Q_INVOKABLE void rollOut()
    {
        if (canRollOut())
        {
            emit rolloutRequested(m_made.product, m_made.version);
        }
    }

    RecipeModel* recipe() { return &m_recipe; }

    OutputModel* output() { return &m_output; }

    Stage stage() const { return m_stage; }

    bool busy() const { return m_stage == Looking || m_stage == Making; }

    QString what() const { return QString::fromStdString(m_recipe.finding().what); }

    QString about() const;
    QString notes() const;
    QString verb() const;
    QString whyNot() const;

    QString destination() const { return m_output.destination(); }

    QString step() const { return m_step; }

    double progress() const { return m_progress; }

    bool stoppable() const { return m_stoppable; }

    QString message() const { return m_message; }

    int messageTone() const { return int(m_tone); }

    bool canShow() const { return !m_message.isEmpty() && m_made.at.isValid(); }

    bool canRollOut() const { return !m_message.isEmpty() && m_rollouts && m_made.release; }

    QString question() const { return m_question.title; }

    QString questionWords() const { return m_question.words; }

    QString questionVerb() const { return m_question.verb; }

signals:
    void changed();
    void progressChanged();
    void messageChanged();
    void asked();
    void looked();   // open() is done, whichever way it went
    void finished(); // so is a make(), also when it only asks something now
    void made(const QString& folder, bool release);
    void rolloutRequested(const QString& product, const QString& version);

private:
    struct Question
    {
        QString title;
        QString words;
        QString verb;
        bool replace = false;
    };

    struct MadeThing
    {
        QUrl at;
        QString product;
        QString version;
        bool release = false;
    }; // as it was made, whatever is typed since

    static QString qs(const std::string& s);
    static QString repoSetting(const std::string& product);
    static QString appSetting(const QString& app);

    void begin(Stage stage, const QString& step);
    void settle(); // the work is over, or was stopped
    void took(const std::optional<packager::Finding>& found, const QString& why);
    void ask(const Question& q);
    void start(bool replace);
    std::optional<Maker::Order> order(bool replace);
    Maker::Host host();
    void finish(const Maker::Order& o, const packager::Packager::Made& m);
    void told(const QString& step);
    void rememberCorrections();
    void putAway(); // what was open, with what was unpacked for it
    void say(const QString& text, ui_style::Tone tone = ui_style::Tone::Neutral);

    RecipeModel m_recipe;
    OutputModel m_output;
    PathPicker::Ask m_pick;
    std::function<void(const QUrl&)> m_show;
    QSettings* m_settings = nullptr;
    std::string m_api;
    Stage m_stage = Waiting;
    // m_unsaved: why the key could not be kept
    QString m_path;
    QString m_step;
    QString m_message;
    QString m_unsaved;
    double m_progress = -1;
    bool m_stoppable = false;
    bool m_rollouts = false;
    ui_style::Tone m_tone = ui_style::Tone::Neutral;
    Question m_question;
    MadeThing m_made;
    QThreadPool m_bin;             // unpacked files are deleted here
    ui_style::BackgroundJob m_job; // last: its thread uses the rest
};

} // namespace updraft::packager_ui

#pragma once
#include "updraft/packager_ui/DropArea.h"
#include "updraft/packager_ui/Export.h"
#include "updraft/packager_ui/OutputForm.h"
#include "updraft/packager_ui/RecipeForm.h"
#include "updraft/packager/Packager.h"
#include "updraft/publish/GitHubPublisher.h"
#include "updraft/ui_style/BackgroundJob.h"
#include "updraft/ui_style/Theme.h"

#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

#include <functional>

class QSettings;

namespace updraft::packager_ui {

using ui_style::BackgroundJob;

// Turns a file of any kind into something agents install: drop it, look over what was filled in, make it.
class UPDRAFT_PACKAGER_UI_EXPORT PackagerView : public QWidget {
    Q_OBJECT
public:
    explicit PackagerView(QWidget *parent = nullptr);
    ~PackagerView() override;

    void open(const QString &path);    // looks at a file or folder; one that was open is put away
    void make();
    void startOver();
    void setSettings(QSettings *settings);   // remembers folders between runs; it has to outlive this
    void offerRollouts() { m_rollouts = true; }   // "Start rollout…" after a release, where there is a console to do it
    void setGitHub(const std::string &api) { m_api = api; m_output->setGitHub(api); }   // tests: a stand-in
    bool busy() const { return m_job->running(); }

    // Asks whether a file may be replaced; tests answer for the person.
    void setConfirm(std::function<bool(const QString &)> confirm) { m_confirm = std::move(confirm); }

    DropArea *dropArea() const { return m_drop; }
    RecipeForm *form() const { return m_form; }
    OutputForm *output() const { return m_output; }
    QPushButton *makeButton() const { return m_make; }
    QPushButton *cancelButton() const { return m_cancel; }
    QPushButton *rolloutButton() const { return m_rollout; }
    QLabel *headline() const { return m_what; }
    QLabel *notes() const { return m_notes; }
    QLabel *message() const { return m_message; }   // how it went, or why it can't be packaged
    QLabel *hint() const { return m_hint; }         // what it is doing, or what is still missing

signals:
    void looked();   // open() is done, whichever way it went
    void made(const QString &folder, bool release);
    void rolloutRequested(const QString &product, const QString &version);

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragLeaveEvent(QDragLeaveEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    QWidget *workPage();
    void show(const packager::Finding &found);
    void showNotes();
    void start(bool replace);
    bool saveToken();
    // A release made in `folder` goes to GitHub; "" or why not.
    static std::string upload(const std::string &folder, const packager::Recipe &recipe, const publish::GitHubPublisher::Config &to, const std::string &repo, const std::string &notes, const std::function<void(const std::string &)> &step);
    void finish(const packager::Packager::Made &m, bool release);
    void say(const QString &text, ui_style::Tone tone);
    void refresh();
    void rememberCorrections();
    static QString signerLine(const packager::Finding &found);

    BackgroundJob *m_job;
    QStackedWidget *m_pages;
    DropArea *m_drop;
    RecipeForm *m_form;
    OutputForm *m_output;
    QLabel *m_what, *m_about, *m_notes, *m_message, *m_hint;
    QFrame *m_messageFrame;
    QPushButton *m_make, *m_cancel, *m_other, *m_reveal, *m_rollout;
    bool m_rollouts = false;
    std::string m_api;
    QSettings *m_settings = nullptr;
    QString m_path, m_madeIn;
    std::function<bool(const QString &)> m_confirm;
};

} // namespace updraft::packager_ui

#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/BackgroundJob.h"
#include "updraft/packager_ui/PathEdit.h"
#include "updraft/publish/PolicyPublisher.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QPushButton>
#include <QSettings>
#include <QWidget>

#include <functional>

namespace updraft::fleet_ui {

// Where the console puts signed policies, and the work of putting them there, off the window's thread and one after the
// other. Remembers the place; a GitHub token is in the system's secret store (keys::KeyRing).
class UPDRAFT_FLEET_UI_EXPORT Publishing : public QObject {
    Q_OBJECT
public:
    using Then = std::function<void(const QString &why)>;   // "" = it worked
    using Outcome = publish::PolicyPublisher::Outcome;

    explicit Publishing(QObject *parent = nullptr);
    void setSettings(QSettings *settings);                  // has to outlive this
    void setCopies(const QString &dir) { m_copies = dir; }  // where the working copies of policies on GitHub are kept

    const publish::Destination &destination() const { return m_to; }
    bool on() const { return m_to.kind != publish::Destination::Kind::None; }
    bool byServer() const { return m_to.kind == publish::Destination::Kind::Server; }   // it signs too: nobody needs a key
    // The fleet server this console is connected to. One that signs is where policies go until a person chooses another place.
    void setServer(const QString &address, bool signs);
    QString name() const { return QString::fromStdString(m_to.name()); }
    void setDestination(const publish::Destination &to);
    QString workingCopy() const;                            // the policy file to edit: the published one itself in a folder

    // Before signing an edit of `file`: does it build on what is published? A working copy that is behind is replaced, and
    // that is a reason to look again.
    void prepare(const QString &file, Then then);
    void bringUpToDate(Then then);                          // the working copy
    void publish(const publish::PolicyFile &policy, const Trust &trust, std::function<void(const Outcome &)> then);
    // Other work on what is published, in turn with the rest. `work` gets the GitHub token; what it returns runs here.
    void alone(std::function<std::function<void()>(const std::string &token)> work);

signals:
    void trustSeen();   // the trust file published beside the policy was looked at, and may be newer than the one known
    void changed();

private:
    using Work = std::function<std::function<void()>(const publish::PolicyPublisher &, const std::string &token)>;   // on the other thread; what it returns, here
    void run(Work work);
    void run(std::function<std::string(const publish::PolicyPublisher &)> work, Then then);
    void lookAtTrust();
    void next();
    std::string token() const;

    publish::Destination m_to;
    QSettings *m_settings = nullptr;
    QString m_server;
    bool m_chosen = false;                                  // by a person, now or in an earlier run
    QString m_copies;
    QList<Work> m_waiting;
    packager_ui::BackgroundJob *m_job;
};

// "Publishing" in Settings.
class UPDRAFT_FLEET_UI_EXPORT PublishingPanel : public QWidget {
    Q_OBJECT
public:
    explicit PublishingPanel(Publishing *publishing, QWidget *parent = nullptr);

    QComboBox *kindBox() const { return m_kind; }
    packager_ui::PathEdit *folderEdit() const { return m_folder; }
    QLineEdit *repoEdit() const { return m_repo; }
    QLineEdit *branchEdit() const { return m_branch; }
    QLineEdit *pathEdit() const { return m_path; }
    QLineEdit *apiEdit() const { return m_api; }
    QLineEdit *tokenEdit() const { return m_token; }
    QPushButton *saveButton() const { return m_save; }
    QLabel *result() const { return m_result; }

private:
    using Kind = publish::Destination::Kind;
    void fill();
    void showWhatMatters();
    void save();
    void say(const QString &text, bool ok);
    publish::Destination entered() const;

    Publishing *m_publishing;
    QFormLayout *m_form;
    QComboBox *m_kind;
    packager_ui::PathEdit *m_folder;
    QLineEdit *m_repo, *m_branch, *m_path, *m_api, *m_token;
    QPushButton *m_save;
    QLabel *m_result;
};

} // namespace updraft::fleet_ui

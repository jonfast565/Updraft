// +--------------------------------------------------------------------------------------------------+
// | File:        Publishing.h                                                                        |
// | Description: Where the console puts approved policies, and the work of putting them there, off   |
// |              the window's thread and one after the other.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/ui_style/BackgroundJob.h"

#include <QList>
#include <QSettings>

#include <functional>

namespace updraft::fleet_ui
{

// Where the console puts approved policies, and the work of putting them there, off the window's thread and one after
// the other. Remembers the place; a GitHub token is in the system's secret store (keys::KeyRing).
class UPDRAFT_CONSOLE_CORE_EXPORT Publishing : public QObject
{
    Q_OBJECT
public:
    using Then = std::function<void(const QString& why)>; // "" = it worked
    using Outcome = publish::PolicyPublisher::Outcome;

    explicit Publishing(QObject* parent = nullptr);
    void setSettings(QSettings* settings); // has to outlive this

    void setCopies(const QString& dir) { m_copies = dir; } // where the working copies of policies on GitHub are kept

    const publish::Destination& destination() const { return m_to; }

    bool on() const { return m_to.kind != publish::Destination::Kind::None; }

    bool byServer() const
    {
        return m_to.kind == publish::Destination::Kind::Server;
    } // it approves too: nobody needs a key

    // The fleet server this console is connected to. One that approves is where policies go until a person chooses
    // another place.
    void setServer(const QString& address, bool approves);

    QString name() const { return QString::fromStdString(m_to.name()); }

    void setDestination(const publish::Destination& to);
    QString workingCopy() const; // the policy file to edit: the published one itself in a folder

    // Before approving an edit of `file`: does it build on what is published? A working copy that is behind is
    // replaced, and that is a reason to look again.
    void prepare(const QString& file, Then then);
    void bringUpToDate(Then then); // the working copy
    void publish(const publish::PolicyFile& policy, const Trust& trust, std::function<void(const Outcome&)> then);
    // Other work on what is published, in turn with the rest. `work` gets the GitHub token; what it returns runs here.
    void alone(std::function<std::function<void()>(const std::string& token)> work);

signals:
    void trustSeen(); // the trust file published beside the policy was looked at, and may be newer than the one known
    void changed();

private:
    using Work = std::function<std::function<void()>(
        const publish::PolicyPublisher&, const std::string& token)>; // on the other thread; what it returns, here
    void run(Work work);
    void run(std::function<std::string(const publish::PolicyPublisher&)> work, Then then);
    void lookAtTrust();
    void next();
    std::string token() const;

    publish::Destination m_to;
    QSettings* m_settings = nullptr;
    QString m_server;
    bool m_chosen = false; // by a person, now or in an earlier run
    QString m_copies;
    QList<Work> m_waiting;
    ui_style::BackgroundJob* m_job;
};

} // namespace updraft::fleet_ui

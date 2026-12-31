// +--------------------------------------------------------------------------------------------------+
// | File:        DraftWatcher.h                                                                      |
// | Description: Commands that an AI client proposed and that wait for a person.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonObject>

#include <map>
#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

// Commands that an AI client proposed and that wait for a person. What one asks for is read from its own text here,
// never from what the server says about it.
class UPDRAFT_CONSOLE_CORE_EXPORT DraftWatcher : public QObject
{
    Q_OBJECT
public:
    struct Draft
    {
        QString id;
        QString by;
        QString reason;
        std::optional<fleet::Command> command; // none: `problem` says why
        QString problem;
    };

    explicit DraftWatcher(QtFleetClient* client, QObject* parent = nullptr);
    ~DraftWatcher() override;

    const std::vector<Draft>& waiting() const { return m_waiting; }

    const Draft* find(const QString& id) const;
    void refresh();
    void deny(const QString& id);
    void approving(const QString& id); // somebody approves this one now
    void
    sent(const fleet::Command& c); // a command went out: when it is what that draft asked for, the draft is settled

signals:
    void changed();
    void notice(const QString& text, updraft::ui_style::Tone tone);

private:
    static Draft read(const QJsonObject& o);
    std::vector<Draft> taken(const QJsonArray& drafts);
    static std::string asks(fleet::Command c); // what it does, without who, when and where
    void settle(const QString& id, const QString& verb, const QJsonObject& body, const QString& done);

    QtFleetClient* m_client;
    quint64 m_watch = 0;
    std::vector<Draft> m_waiting;
    std::map<QString, QByteArray> m_first; // digests of the waiting ones as they were first shown here
    QString m_approving;
    std::string m_asks;
};

} // namespace updraft::fleet_ui

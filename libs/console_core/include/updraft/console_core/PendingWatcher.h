// +--------------------------------------------------------------------------------------------------+
// | File:        PendingWatcher.h                                                                    |
// | Description: The commands that wait on the server for a second person, and the way a decision    |
// |              goes back to it.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <QByteArray>
#include <QString>

#include <functional>
#include <vector>

namespace updraft::fleet_ui
{

// The commands that wait on the server for a second person, and the way a decision goes back to it.
class UPDRAFT_CONSOLE_CORE_EXPORT PendingWatcher : public QObject
{
    Q_OBJECT
public:
    enum class Decision
    {
        None,
        Approve,
        Deny
    };

    struct Outcome
    {
        Decision decision = Decision::None;
        QByteArray approval; // the signature over the bytes shown, for the server
    };

    explicit PendingWatcher(QtFleetClient* client, QObject* parent = nullptr);
    void setTrust(const Trust& trust);

    const Trust& trust() const { return m_trust; }

    // The window shows all of the command and calls decide() when the person has. Without one nothing is decided.
    using Ask = std::function<void(const fleet::CommandReview& review, const std::vector<std::string>& older)>;

    void setAsk(Ask ask) { m_ask = std::move(ask); }

    void decide(const QString& id, const Outcome& o);
    void refresh();
    void review(const QString& id);

    const std::vector<fleet::CommandReview>& waiting() const { return m_waiting; }

    int unreadable() const { return m_unreadable; } // more that this version can't read

    qint64 highestSerial(const std::string& account) const; // among its commands that wait: their serials are taken

signals:
    void changed();
    void notice(const QString& text, updraft::ui_style::Tone tone);

private:
    void open();
    void post(const QString& path, const QByteArray& body, const QString& done);

    QtFleetClient* m_client;
    Trust m_trust;
    base::Json m_answer; // the server's last answer, read again when the trust file changes
    std::vector<fleet::CommandReview> m_waiting;
    int m_unreadable = 0;
    Ask m_ask;
};

} // namespace updraft::fleet_ui

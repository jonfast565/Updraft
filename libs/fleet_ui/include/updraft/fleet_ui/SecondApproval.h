#pragma once
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonObject>
#include <functional>
#include <vector>

namespace updraft::fleet_ui
{

// Words about signatures for the console's tables: names come from the trust file, never from the server.
class UPDRAFT_FLEET_UI_EXPORT ApproverText
{
public:
    // Who approved a command, from a machine's result ("approvers"); "" when it does not say.
    static QString of(const QJsonObject& result, const Trust& trust);
    static QString refusal(const QString& code);      // "unknown key", or the code itself when it is not about keys
    static QString describe(const fleet::Command& c); // "Install acme-app 2.1.0", "Run a script"
};

// The script of a waiting command is encrypted for whoever may approve it: it is read with that person's key, before they decide.
class UPDRAFT_FLEET_UI_EXPORT ReviewKey
{
public:
    static QString read(fleet::CommandReview* review,
                        const keys::KeyRef& key); // why not, or ""; nothing to do when it was read or holds no script
};

// The commands that wait on the server for a second person, and the way a decision goes back to it.
class UPDRAFT_FLEET_UI_EXPORT PendingWatcher : public QObject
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

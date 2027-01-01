// +--------------------------------------------------------------------------------------------------+
// | File:        DeskController.h                                                                    |
// | Description: Screen sharing, control and macros on this machine, for the person at it: asks      |
// |              them, keeps the banner up for as long as anything runs, and does the work the agent |
// |              cannot.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/DeskClient.h"
#include "updraft/client/DeskOffer.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HostSession.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/desk/MacroRun.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ui/DeskBanners.h"
#include "updraft/ui/DeskConsent.h"
#include "updraft/ui/Export.h"
#include "updraft/ui_style/Notifier.h"

#include <QObject>
#include <QPointer>
#include <QStringList>

#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace updraft::sound
{

class SoundDevices;

}

namespace updraft::ui
{

// Screen sharing, control and macros on this machine, for the person at it: asks them, keeps the banner up for as long
// as anything runs, and does the work the agent cannot. One thing at a time, from whichever agent offered it.
class UPDRAFT_UI_EXPORT DeskController : public QObject
{
    Q_OBJECT
public:
    struct Options
    {
        std::function<std::unique_ptr<desk::Desktop>()> desktop; // empty = this platform's own (desk::Backends)
        std::function<ipc::Peer(std::intptr_t)> serverLookup;    // tests: who serves the agent's socket
        std::function<bool(const std::string&, const ipc::Peer&)> systemCheck; // tests
        std::function<std::shared_ptr<sound::SoundDevices>()> sound;           // empty = this computer's
        int answerSeconds = 30;
        int helloMs = 4000;
        int lookAgainMs = 15000; // while this desktop cannot share its screen or be controlled
    };

    // `agents`: the agents' socket names, as QtAgentClient takes them.
    DeskController(const QStringList& agents, notify::Notifier* notifier, QObject* parent = nullptr);
    DeskController(const QStringList& agents, notify::Notifier* notifier, Options options, QObject* parent = nullptr);
    ~DeskController() override;
    void start();

    bool running() const { return m_session || m_macro; }

    DeskConsent* consent() const { return m_consent; }

    DeskConsent* microphoneQuestion() const { return m_hears; } // while a session is on

    DeskBanner* banner() const { return m_banners ? m_banners->first() : nullptr; } // null when nothing runs

    DeskBanners* banners() const { return m_banners.get(); }

private:
    void onOffer(client::DeskClient* from, const base::Json& offer);
    void onSharing(client::DeskClient* from, const base::Json& sharing);
    void hideShared();
    void onLost(client::DeskClient* from);
    base::Json status();
    void lookAtDesktop();
    void tellDesktop();
    void begin(client::DeskClient* from, const base::Json& offer);
    void ask();
    void refuse(const std::string& why);
    void allow(bool onlySeeing = false);
    void runSession();
    void addSoundEvents(desk::HostSession::Events* events);
    void askMicrophone(bool asking); // or the question is over
    void onDoing();                  // the viewer does something more, or less
    void runMacro();
    void showBanner(const QString& text);
    void onMacro(const desk::MacroPlayer::Progress& p);
    void sessionEnded(const desk::HostSession::Summary& s);
    void macroEnded(const desk::MacroPlayer::Progress& p);
    void finish(base::Json summary);
    void endAll(); // the End button
    void reset();
    void notice(const std::string& text);
    QString who() const;       // the name given, marked as nobody's word but theirs
    QString shownText() const; // the banner's, while a session runs
    static QString doingText(const QString& who, const client::DeskClient::Doing& doing);
    static QString wayOut();

    const std::string& id() const { return m_offer->command.id; }

    // Any thread: runs `f` on this object's thread, unless the offer it was for (`turn`) is over by then.
    void later(int turn, std::function<void()> f);

    io::QtReactor m_reactor; // before the clients, which run on it
    notify::Notifier* m_notifier;
    Options m_opt;
    std::vector<std::unique_ptr<client::DeskClient>> m_clients;
    std::future<std::unique_ptr<desk::Desktop>> m_making;
    std::unique_ptr<desk::Desktop> m_desktop; // stays the same while there is an offer
    desk::Clock::time_point m_lookedAt{};
    client::DeskClient* m_shared = nullptr; // whose helper shows this screen; the banner is for that then
    client::DeskClient* m_from = nullptr;   // who offered m_offer
    std::optional<client::DeskOffer> m_offer;
    client::DeskClient::Doing m_doing; // the viewer, now
    bool m_held = false;               // the person's own mouse and keyboard, by the session
    int m_turn = 0;                    // counts offers
    std::set<std::string> m_seen;      // the commands dealt with: each is good for once
    QPointer<DeskConsent> m_consent;
    QPointer<DeskConsent> m_hears; // the question about the microphone
    std::unique_ptr<DeskBanners> m_banners;
    std::unique_ptr<desk::HostSession> m_session;
    std::unique_ptr<desk::MacroRun> m_macro;
};

} // namespace updraft::ui

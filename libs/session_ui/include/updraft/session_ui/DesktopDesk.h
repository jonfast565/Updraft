// +--------------------------------------------------------------------------------------------------+
// | File:        DesktopDesk.h                                                                       |
// | Description: One machine's screen without its window: asks for a session (an approved desktop    |
// |              command), waits for the machine and the person at it, then shows and, when allowed, |
// |              controls it.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/MacroRecorder.h"
#include "updraft/desk/ViewerSession.h"
#include "updraft/fleet_forms/MacroForm.h"
#include "updraft/session_ui/DeskPane.h"
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/SessionDesk.h"
#include "updraft/session_ui/SoundLineModel.h"

#include <QTimer>

#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace updraft::fleet_ui
{

// One machine's screen without its window: asks for a session (an approved desktop command), waits for the machine and
// the person at it, then shows and, when allowed, controls it. Macros are recorded, edited and played here, or sent.
class UPDRAFT_SESSION_UI_EXPORT DesktopDesk : public SessionDesk
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SessionWindows")
    Q_PROPERTY(updraft::fleet_ui::DeskPane* pane READ pane CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MacroForm* macro READ macro CONSTANT FINAL)
    Q_PROPERTY(QString code READ code NOTIFY changed FINAL) // the banner there shows the same
    Q_PROPERTY(QString stats READ stats NOTIFY statsChanged FINAL)
    Q_PROPERTY(QStringList displays READ displays NOTIFY changed FINAL)
    Q_PROPERTY(int display READ display NOTIFY changed FINAL)
    Q_PROPERTY(bool acts READ acts NOTIFY changed FINAL) // control is taken: what is done here is done there
    Q_PROPERTY(QString whyNotControl READ whyNotControl NOTIFY changed FINAL) // why it can't be taken
    Q_PROPERTY(bool attends READ attends NOTIFY changed FINAL)                // Ctrl+Alt+Del can be pressed there
    Q_PROPERTY(QString holdAct READ holdAct NOTIFY changed FINAL) // a button's; "" = there is nothing to say yet
    Q_PROPERTY(QString whyNotHold READ whyNotHold NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::SoundLineModel* machineSound READ machineSound CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SoundLineModel* roomSound READ roomSound CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SoundLineModel* voice READ voice CONSTANT FINAL)
    Q_PROPERTY(bool watched READ watched WRITE setWatched FINAL) // the window is there to be seen
    Q_PROPERTY(bool recording READ recording NOTIFY changed FINAL)
    Q_PROPERTY(bool playing READ playing NOTIFY changed FINAL)
    Q_PROPERTY(bool recordAsks READ recordAsks NOTIFY changed FINAL) // a macro is there already
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)          // about the macro: what became of it
    Q_PROPERTY(QString whyNotRecord READ whyNotRecord NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotPlay READ whyNotPlay NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotSend READ whyNotSend NOTIFY changed FINAL)
public:
    DesktopDesk(ConsoleCore* core, const QString& machine, const QString& machineName, QSettings* settings = nullptr,
                QObject* parent = nullptr);
    ~DesktopDesk() override;
    static constexpr auto kLighter = "desk/lighter"; // the setting: less data, off unless somebody turned it on

    DeskPane* pane() { return &m_pane; }

    MacroForm* macro() { return &m_macro; }

    SoundLineModel* machineSound() { return &m_machineSound; }

    SoundLineModel* roomSound() { return &m_roomSound; }

    SoundLineModel* voice() { return &m_voice; }

    // Tests: devices that are made up, instead of this computer's.
    void setSoundDevices(std::function<std::shared_ptr<sound::SoundDevices>()> devices)
    {
        m_soundDevices = std::move(devices);
    }

    QString code() const { return m_code; }

    QString stats() const { return m_stats; }

    QStringList displays() const { return m_displays; }

    int display() const { return m_display; }

    bool live() const override { return m_live; }

    bool acts() const { return m_live && m_controls && verified(); }

    QString whyNotControl() const;

    bool attends() const { return acts() && m_backend == "windows-system"; }

    bool recording() const { return m_recorder.has_value(); }

    bool playing() const { return m_playing; }

    bool recordAsks() const { return !m_recorder && !m_macro.empty(); }

    QString note() const { return m_note; }

    QString whyNotRecord() const;
    QString whyNotPlay() const;
    QString whyNotSend() const;

    bool watched() const { return m_watched; }

    void setWatched(bool on);

    Q_INVOKABLE void select(int display);
    Q_INVOKABLE void toggleControl(); // takes it, or gives it back
    Q_INVOKABLE void pressAttention();
    Q_INVOKABLE void toggleHold(); // the person's own mouse and keyboard there
    QString holdAct() const;
    QString whyNotHold() const;
    Q_INVOKABLE void record(); // starts, or stops
    Q_INVOKABLE void play();   // the same
    Q_INVOKABLE void send();   // as an approved command, to run without a session
    Q_INVOKABLE void openMacro();

signals:
    void statsChanged();

protected:
    fleet::BuiltCommand command(const fleet::SessionGrant& common, std::int64_t lastSerial) override;
    void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& grant,
                   sealed::Handshake::KeyPair keys, const std::string& knownKey) override;

    bool connected() const override { return m_session != nullptr; }

    void accepted() override;
    void requested() override;
    void hangUp() override;
    void drop() override;
    QString reason(const QString& code) const override;
    QString howToCompare(const QString& code, const QString& print) const override;
    QString liveHint(bool capturing) const override;

private:
    static QString clean(const std::string& s);
    static QString spaced(const QString& code);
    static QString steps(std::size_t n);

    desk::ViewerSession::Events events();
    void addInputEvents(desk::ViewerSession::Events* events, int turn); // the pointer, macros, who holds the input
    void onControlled(bool on);
    void onWelcome(const desk::Messages::Welcome& w);
    void onPicture(const desk::ViewerSession::Shown& s); // on the session's thread
    void showPicture();
    void onNotice(const std::string& code);
    void onMacro(const desk::Messages::MacroState& m);
    void showLive(bool live);
    void showStats();
    void connectSound();
    void attachSound(desk::ViewerSound* sound);

    std::array<SoundLineModel*, desk::kSoundLines> soundLines() { return { &m_machineSound, &m_roomSound, &m_voice }; }

    void input(const desk::InputEvent& e);
    void startRecording();
    void stopRecording();
    void replacing(std::function<void()> then); // the macro that is there; asks when there is one
    void say(const QString& note);

    DeskPane m_pane;
    MacroForm m_macro;
    SoundLineModel m_machineSound;
    SoundLineModel m_roomSound;
    SoundLineModel m_voice;
    QTimer m_meter; // how loud it is, while there is sound
    std::function<std::shared_ptr<sound::SoundDevices>()> m_soundDevices;
    QTimer m_tick;
    QString m_code;
    QString m_stats;
    QString m_note;
    QStringList m_displays;
    int m_display = 0;
    std::string m_backend;
    std::optional<desk::LocalInput> m_held; // as the machine says; nothing until something was done there
    std::string m_whyNot;                   // control can't be taken, as the machine says
    bool m_live = false;
    bool m_controls = false;
    bool m_macrosAllowed = false;
    bool m_playing = false;
    bool m_lighter = false;
    bool m_welcomed = false;
    bool m_watched = true;
    std::optional<desk::MacroRecorder> m_recorder;
    std::mutex m_pictureLock;
    desk::ImagePtr m_newest; // decoded, not shown yet
    desk::Codec m_codec = desk::Codec::Tiles;
    std::unique_ptr<desk::ViewerSession> m_session; // last: its thread uses the ones above
};

} // namespace updraft::fleet_ui

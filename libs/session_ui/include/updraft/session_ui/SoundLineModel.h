// +--------------------------------------------------------------------------------------------------+
// | File:        SoundLineModel.h                                                                    |
// | Description: One way sound goes in a desktop session, as its button and what is behind the       |
// |              button show it: the machine's sound, its microphone, or one's own.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/ViewerSound.h"
#include "updraft/session_ui/Export.h"

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <vector>

namespace updraft::fleet_ui
{

// One way sound goes in a desktop session, as its button and what is behind the button show it: the machine's sound,
// its microphone, or one's own. Volume and this computer's devices are remembered here.
class UPDRAFT_SESSION_UI_EXPORT SoundLineModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DesktopDesk")
    Q_PROPERTY(bool mine READ mine CONSTANT FINAL)             // this computer's microphone
    Q_PROPERTY(bool microphone READ microphone CONSTANT FINAL) // either one's, for the icon
    Q_PROPERTY(QString name READ name CONSTANT FINAL)
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL) // the button's
    Q_PROPERTY(QString act READ act NOTIFY changed FINAL)   // what a click does
    Q_PROPERTY(bool on READ on NOTIFY changed FINAL)
    Q_PROPERTY(bool muted READ muted NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed FINAL) // 0 to 2; 1 = as it comes
    Q_PROPERTY(double level READ level NOTIFY levelChanged FINAL)              // 0 to 1, now
    Q_PROPERTY(QString hereName READ hereName CONSTANT FINAL)
    Q_PROPERTY(QStringList here READ here NOTIFY changed FINAL) // this computer's devices for it
    Q_PROPERTY(int hereAt READ hereAt NOTIFY changed FINAL)
    Q_PROPERTY(QString thereName READ thereName CONSTANT FINAL)
    Q_PROPERTY(QStringList there READ there NOTIFY changed FINAL) // the machine's; none: there is nothing to choose
    Q_PROPERTY(int thereAt READ thereAt NOTIFY changed FINAL)
public:
    SoundLineModel(desk::SoundLine line, QSettings* settings, QObject* parent = nullptr);

    bool mine() const { return m_line == desk::SoundLine::Voice; }

    bool microphone() const { return m_line != desk::SoundLine::Machine; }

    QString name() const;
    QString text() const;
    QString act() const;

    bool on() const { return m_state.step == desk::SoundStep::On; }

    bool muted() const { return m_muted; }

    QString whyNot() const;

    double volume() const { return m_volume; }

    double level() const { return m_level; }

    QString hereName() const;
    QStringList here() const;
    int hereAt() const;
    QString thereName() const;
    QStringList there() const;

    int thereAt() const { return m_thereAt; }

    void setVolume(double volume);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void look(); // for devices, when somebody is about to choose
    Q_INVOKABLE void chooseHere(int index);
    Q_INVOKABLE void chooseThere(int index);

    // By DesktopDesk.
    void attach(desk::ViewerSound* sound); // null: the session is over
    void follow(const QString& device);    // the other line's loudspeaker was chosen
    void allow(bool trusted);              // the codes were compared
    void refresh();                        // something changed there
    void measure();                        // the level

signals:
    void changed();
    void levelChanged();
    void hereChosen(const QString& device); // the loudspeaker is one for both lines that need it
    void said(const QString& text);         // what became of it; "" = that is over

private:
    static QStringList names(const std::vector<sound::SoundDevice>& devices);
    QString key(const char* what) const;
    void useHere();

    desk::SoundLine m_line;
    QSettings* m_settings;
    desk::ViewerSound* m_sound = nullptr;
    desk::ViewerSound::State m_state;
    QString m_whyNot;
    std::vector<sound::SoundDevice> m_here;
    std::vector<sound::SoundDevice> m_there;
    QString m_hereDevice; // "" = the system's choice
    int m_thereAt = 0;
    double m_volume = 1;
    double m_level = 0;
    bool m_trusted = false;
    bool m_muted = false;
};

} // namespace updraft::fleet_ui

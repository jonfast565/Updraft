// +--------------------------------------------------------------------------------------------------+
// | File:        DeskBanners.h                                                                       |
// | Description: The same banner on every screen, so there is one on whichever is being shared.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/DeskBanner.h"
#include "updraft/ui/Export.h"

#include <QList>
#include <QObject>

#include <functional>

class QScreen;

namespace updraft::ui
{

// The same banner on every screen, so there is one on whichever is being shared. Screens that come and go while it is
// up get and lose theirs.
class UPDRAFT_UI_EXPORT DeskBanners : public QObject
{
    Q_OBJECT
public:
    explicit DeskBanners(QObject* parent = nullptr);
    ~DeskBanners() override;
    void say(const QString& text);
    void setCode(const QString& code);
    void setLive(bool live);
    void setPaused(bool paused);
    void setMicrophone(bool on);
    void present();
    void hide();

    DeskBanner* first() const { return m_all.isEmpty() ? nullptr : m_all.first(); } // the main screen's

    const QList<DeskBanner*>& all() const { return m_all; }

signals:
    void endRequested();
    void continueRequested();
    void microphoneOffRequested();

private:
    void add(QScreen* screen);
    void remove(QScreen* screen);
    QList<DeskBanner*> m_all;
    QString m_text;
    QString m_code;
    bool m_live = false;
    bool m_paused = false;
    bool m_microphone = false;
};

} // namespace updraft::ui

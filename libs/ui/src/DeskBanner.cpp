#include "updraft/ui/DeskBanner.h"

#include "updraft/ui/StayOnTop.h"

#include <QCursor>
#include <QGuiApplication>

#include <algorithm>

namespace updraft::ui
{

DeskBanner::DeskBanner(QScreen* screen)
    : Notice(nullptr),
      m_screen(screen ? screen : QGuiApplication::primaryScreen())
{
    make("DeskBannerView", "banner");
    window()->setProperty("_q_macAlwaysShowToolWindow", true); // also while another app is in front
    connect(window(), &QWindow::widthChanged, this, &DeskBanner::place);
    connect(&m_timer, &QTimer::timeout, this, &DeskBanner::keepVisible);
}

void DeskBanner::say(const QString& text)
{
    m_text = text;
    emit changed();
}

void DeskBanner::setCode(const QString& code)
{
    m_code = code;
    emit changed();
}

void DeskBanner::setLive(bool live)
{
    m_since.invalidate();

    if (live)
    {
        m_since.start();
    }

    emit changed();
}

void DeskBanner::setPaused(bool paused)
{
    m_paused = paused;
    emit changed();
}

void DeskBanner::setMicrophone(bool on)
{
    m_microphone = on;
    emit changed();
}

QString DeskBanner::clock() const
{
    if (!m_since.isValid())
    {
        return {};
    }

    const qint64 s = m_since.elapsed() / 1000;

    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

int DeskBanner::room() const
{
    return m_screen ? std::max(200, m_screen->availableGeometry().width() - (m_microphone ? 600 : 420)) : 600;
}

// In the middle of the top of its screen, until somebody moves it.
void DeskBanner::place()
{
    if (!m_screen || m_moved)
    {
        return;
    }

    const QRect rect = m_screen->availableGeometry();

    window()->setPosition(rect.center().x() - window()->width() / 2, rect.top() + 8);
}

void DeskBanner::present()
{
    if (m_screen)
    {
        window()->setScreen(m_screen);
    }

    place();
    StayOnTop::everywhere(window());
    show();
    m_timer.start(1000);
}

void DeskBanner::dismiss()
{
    m_timer.stop();
    window()->hide();
}

// Some window managers let other windows on top, or hide it with the app: once a second it comes back.
void DeskBanner::keepVisible()
{
    emit changed(); // the clock

    if (!isVisible() || window()->windowStates().testFlag(Qt::WindowMinimized))
    {
        window()->showNormal();
    }

    if (!StayOnTop::isEverywhere(window()))
    {
        StayOnTop::everywhere(window()); // Qt sets the window up anew when it is shown again
    }

    StayOnTop::front(window());
}

void DeskBanner::grab()
{
    m_grab = QCursor::pos() - window()->position();
}

void DeskBanner::drag()
{
    const QPoint to = QCursor::pos() - m_grab;
    const QScreen* screen = QGuiApplication::screenAt(QCursor::pos());

    if (!screen)
    {
        return;
    }

    m_moved = true;

    const QRect rect = screen->availableGeometry();

    window()->setPosition(std::clamp(to.x(), rect.left(), std::max(rect.left(), rect.right() - window()->width())),
                          std::clamp(to.y(), rect.top(), std::max(rect.top(), rect.bottom() - window()->height())));
}

} // namespace updraft::ui

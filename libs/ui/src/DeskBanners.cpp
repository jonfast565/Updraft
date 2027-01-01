#include "updraft/ui/DeskBanners.h"

#include <QGuiApplication>
#include <QScreen>

#include <utility>

namespace updraft::ui
{

DeskBanners::DeskBanners(QObject* parent)
    : QObject(parent)
{
    const QList<QScreen*> screens = QGuiApplication::screens(); // the main one first
    for (QScreen* s : screens)
    {
        add(s);
    }
}

DeskBanners::~DeskBanners()
{
    qDeleteAll(m_all);
}

void DeskBanners::add(QScreen* screen)
{
    auto* deskBanner = new DeskBanner(screen);

    connect(deskBanner, &DeskBanner::endRequested, this, &DeskBanners::endRequested);
    connect(deskBanner, &DeskBanner::continueRequested, this, &DeskBanners::continueRequested);
    connect(deskBanner, &DeskBanner::microphoneOffRequested, this, &DeskBanners::microphoneOffRequested);
    deskBanner->say(m_text);

    if (!m_code.isEmpty())
    {
        deskBanner->setCode(m_code);
    }

    deskBanner->setLive(m_live);
    deskBanner->setPaused(m_paused);
    deskBanner->setMicrophone(m_microphone);
    m_all << deskBanner;
}

void DeskBanners::remove(QScreen* screen)
{
    for (DeskBanner* b : QList<DeskBanner*>(m_all))
    {
        if (b->onScreen() != screen || m_all.size() == 1)
        {
            continue; // never the last one
        }

        m_all.removeOne(b);
        b->deleteLater();
    }
}

void DeskBanners::present()
{
    for (DeskBanner* b : std::as_const(m_all))
    {
        b->present();
    }

    const auto onScreenAdded = [this](QScreen* s)
    {
        add(s);
        m_all.last()->present();
    };

    connect(qGuiApp, &QGuiApplication::screenAdded, this, onScreenAdded);

    const auto onScreenRemoved = [this](QScreen* s)
    {
        remove(s);
    };

    connect(qGuiApp, &QGuiApplication::screenRemoved, this, onScreenRemoved);
}

void DeskBanners::hide()
{
    disconnect(qGuiApp, nullptr, this, nullptr);

    for (DeskBanner* b : std::as_const(m_all))
    {
        b->dismiss();
    }
}

void DeskBanners::say(const QString& text)
{
    m_text = text;

    for (DeskBanner* b : std::as_const(m_all))
    {
        b->say(text);
    }
}

void DeskBanners::setCode(const QString& code)
{
    m_code = code;

    for (DeskBanner* b : std::as_const(m_all))
    {
        b->setCode(code);
    }
}

void DeskBanners::setLive(bool live)
{
    m_live = live;

    for (DeskBanner* b : std::as_const(m_all))
    {
        b->setLive(live);
    }
}

void DeskBanners::setPaused(bool paused)
{
    m_paused = paused;

    for (DeskBanner* b : std::as_const(m_all))
    {
        b->setPaused(paused);
    }
}

void DeskBanners::setMicrophone(bool on)
{
    m_microphone = on;

    for (DeskBanner* b : std::as_const(m_all))
    {
        b->setMicrophone(on);
    }
}

} // namespace updraft::ui

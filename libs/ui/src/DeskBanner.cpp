#include "updraft/ui/DeskBanner.h"

#include "updraft/ui/StayOnTop.h"
#include "updraft/ui_style/Theme.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QScreen>

#include <algorithm>

namespace updraft::ui {

DeskBanner::DeskBanner(QScreen *screen)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus), m_text(new QLabel),
      m_code(new QLabel), m_time(new QLabel), m_end(new QPushButton(tr("End"))), m_continue(new QPushButton(tr("Continue"))),
      m_screen(screen ? screen : QGuiApplication::primaryScreen())
{
    setObjectName(QStringLiteral("deskBanner"));
    setWindowTitle(tr("Screen sharing"));
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);   // also while another app is in front
    setAttribute(Qt::WA_StyledBackground);
    // One look in light and dark: it must be told apart from every window under it.
    setStyleSheet(QStringLiteral("#deskBanner { background: #b42318; border-radius: 10px; }"
                                 "QLabel { color: white; } QLabel#code { font-weight: 600; }"
                                 "QPushButton { background: white; color: #7a1a12; border: none; border-radius: 6px; padding: 5px 14px; font-weight: 600; }"
                                 "QPushButton:hover { background: #ffe9e6; }"));
    m_code->setObjectName(QStringLiteral("code"));
    m_text->setTextFormat(Qt::PlainText);
    m_end->setAccessibleName(tr("End"));
    m_continue->setAccessibleName(tr("Continue the macro"));
    m_continue->hide();
    m_code->hide();
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(16, 8, 10, 8);
    l->setSpacing(14);
    l->addWidget(m_text, 1);
    l->addWidget(m_code);
    l->addWidget(m_time);
    l->addWidget(m_continue);
    l->addWidget(m_end);
    connect(m_end, &QPushButton::clicked, this, &DeskBanner::endRequested);
    connect(m_continue, &QPushButton::clicked, this, &DeskBanner::continueRequested);
    connect(&m_timer, &QTimer::timeout, this, &DeskBanner::keepVisible);
}

void DeskBanner::say(const QString &text)
{
    m_text->setText(text);
    m_text->setAccessibleName(text);
    adjustSize();
}

void DeskBanner::setCode(const QString &code)
{
    m_code->setText(tr("Code %1 %2").arg(code.left(3), code.mid(3)));
    m_code->setToolTip(tr("The person connecting sees the same code. If it differs, press End."));
    m_code->setVisible(!code.isEmpty());
    adjustSize();
}

void DeskBanner::setLive(bool live)
{
    if (live) m_since.start();
    else m_since.invalidate();
    m_time->setText(live ? QStringLiteral("0:00") : QString());
}

void DeskBanner::setPaused(bool paused)
{
    m_continue->setVisible(paused);
    adjustSize();
}

void DeskBanner::present()
{
    adjustSize();
    if (m_screen) {
        setScreen(m_screen);
        const QRect r = m_screen->availableGeometry();
        move(r.center().x() - width() / 2, r.top() + 8);
    }
    StayOnTop::everywhere(this);
    show();
    raise();
    m_timer.start(1000);
}

void DeskBanner::dismiss()
{
    m_timer.stop();
    hide();
}

// Some window managers let other windows on top, or hide it with the app: once a second it comes back.
void DeskBanner::keepVisible()
{
    if (m_since.isValid()) {
        const qint64 s = m_since.elapsed() / 1000;
        m_time->setText(QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0')));
    }
    if (!isVisible() || isMinimized()) showNormal();
    if (!StayOnTop::isEverywhere(this)) StayOnTop::everywhere(this);   // Qt sets the window up anew when it is shown again
    raise();
}

void DeskBanner::closeEvent(QCloseEvent *e)
{
    e->ignore();
    emit endRequested();
}

// It can be moved off what it covers, but not off the screen.
void DeskBanner::mousePressEvent(QMouseEvent *e) { m_grab = e->globalPosition().toPoint() - pos(); }

void DeskBanner::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint to = e->globalPosition().toPoint() - m_grab;
    const QScreen *s = QGuiApplication::screenAt(e->globalPosition().toPoint());
    if (!s) return;
    const QRect r = s->availableGeometry();
    move(std::clamp(to.x(), r.left(), std::max(r.left(), r.right() - width())), std::clamp(to.y(), r.top(), std::max(r.top(), r.bottom() - height())));
}

} // namespace updraft::ui

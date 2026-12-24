#include "updraft/ui_style/EmptyState.h"
#include "updraft/ui_style/Metrics.h"
#include "updraft/ui_style/Parts.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QPainter>
#include <QVBoxLayout>

namespace updraft::ui_style {

EmptyState::EmptyState(Glyph glyph, const QString &title, const QString &text, const QString &action, QWidget *parent)
    : QWidget(parent), m_glyph(glyph), m_icon(new QLabel), m_title(new QLabel(title)), m_text(new QLabel(text))
{
    auto *l = new QVBoxLayout(this);
    l->setAlignment(Qt::AlignCenter);
    l->setSpacing(8);
    m_icon->setAlignment(Qt::AlignCenter);
    m_icon->setFixedSize(60, 60);
    m_title->setAlignment(Qt::AlignCenter);
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_text->setAlignment(Qt::AlignCenter);
    m_text->setWordWrap(true);
    m_text->setProperty("muted", true);
    l->addWidget(m_icon, 0, Qt::AlignHCenter);
    l->addWidget(m_title);
    l->addWidget(m_text);
    if (!action.isEmpty()) {
        m_button = new QPushButton(action);
        Buttons::primary(m_button);
        l->addSpacing(6);
        l->addWidget(m_button, 0, Qt::AlignHCenter);
    }
    refreshIcon();
}

void EmptyState::setTexts(const QString &title, const QString &text)
{
    m_title->setText(title);
    m_text->setText(text);
}

void EmptyState::refreshIcon()
{
    const QPalette &p = palette();
    const QColor disc = mix(p.color(QPalette::Window), p.color(QPalette::WindowText), 0.12);
    const qreal dpr = devicePixelRatioF();
    QPixmap pm(QSize(60, 60) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(disc);
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(0, 0, 60, 60);
    painter.drawPixmap(16, 16, glyphPixmap(m_glyph, 28, mutedText(p), dpr));
    m_icon->setPixmap(pm);
}

void EmptyState::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) refreshIcon();
}

ListStates::ListStates(QWidget *list, EmptyState *empty, QWidget *parent)
    : QStackedWidget(parent), m_empty(empty), m_loading(new EmptyState(Glyph::Clock, tr("Loading…"), {})),
      m_noMatch(new EmptyState(Glyph::Info, tr("No matches"), {}, tr("Clear filters"))),
      m_failed(new EmptyState(Glyph::Alert, tr("Could not load this"), {}, tr("Try again")))
{
    for (QWidget *w : std::initializer_list<QWidget *>{list, m_loading, m_empty, m_noMatch, m_failed}) addWidget(w);   // in the order of State
    connect(m_noMatch->button(), &QPushButton::clicked, this, &ListStates::clearFilters);
    connect(m_failed->button(), &QPushButton::clicked, this, &ListStates::tryAgain);
    setCurrentIndex(int(m_state));
}

void ListStates::setState(State s, const QString &why)
{
    m_state = s;
    if (s == State::Failed) m_failed->setTexts(tr("Could not load this"), why);
    setCurrentIndex(int(s));
}

} // namespace updraft::ui_style

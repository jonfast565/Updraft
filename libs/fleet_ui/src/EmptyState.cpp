#include "updraft/fleet_ui/EmptyState.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QPainter>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

EmptyState::EmptyState(ui_style::Glyph glyph, const QString &title, const QString &text, const QString &action, QWidget *parent)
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
        m_button->setObjectName(QStringLiteral("primary"));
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
    const QColor disc = ui_style::mix(p.color(QPalette::Window), p.color(QPalette::WindowText), 0.12);
    QPixmap pm(60, 60);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(disc);
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(pm.rect());
    painter.drawPixmap(16, 16, ui_style::glyphPixmap(m_glyph, 28, ui_style::mutedText(p)));
    m_icon->setPixmap(pm);
}

void EmptyState::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) refreshIcon();
}

} // namespace updraft::fleet_ui

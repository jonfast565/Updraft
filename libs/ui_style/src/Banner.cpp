#include "updraft/ui_style/Banner.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Metrics.h"

#include <QAccessible>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace updraft::ui_style {

class Banner::Row : public QFrame {
public:
    Row(const Message &m, Banner *owner) : QFrame(owner), message(m), m_icon(new QLabel), m_owner(owner)
    {
        setObjectName(QStringLiteral("callout"));
        auto *words = new QLabel(m.text);
        words->setTextFormat(Qt::PlainText);
        words->setWordWrap(true);
        words->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *l = new QHBoxLayout(this);
        l->setContentsMargins(Metrics::Medium, Metrics::Small, Metrics::Small, Metrics::Small);
        l->setSpacing(Metrics::Small);
        l->addWidget(m_icon, 0, Qt::AlignTop);
        l->addWidget(words, 1);
        if (!m.action.isEmpty()) l->addWidget(actionButton());
        l->addWidget(closeButton(), 0, Qt::AlignTop);
        Callout::apply(this, m.tone);
        paintIcon();
    }

    void fadeAfter(int ms)
    {
        m_timer.setSingleShot(true);
        m_timer.setInterval(ms);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this] { m_owner->drop(this); });
        m_timer.start();
    }

    Message message;

protected:
    void enterEvent(QEnterEvent *) override { m_timer.stop(); }   // someone is reading it
    void leaveEvent(QEvent *) override { if (m_timer.interval() > 0) m_timer.start(); }
    void changeEvent(QEvent *e) override
    {
        QFrame::changeEvent(e);
        if (e->type() == QEvent::PaletteChange) QMetaObject::invokeMethod(this, [this] { paintIcon(); }, Qt::QueuedConnection);   // once the window has the new palette
    }

private:
    QPushButton *actionButton()
    {
        auto *b = new QPushButton(message.action);
        b->setAutoDefault(false);
        QObject::connect(b, &QPushButton::clicked, this, [act = message.act] { if (act) act(); });
        return b;
    }
    QToolButton *closeButton()
    {
        auto *b = new QToolButton;
        b->setIcon(icon(Glyph::Cancel));
        b->setObjectName(QStringLiteral("flat"));
        b->setAccessibleName(Banner::tr("Dismiss this message"));
        b->setToolTip(Banner::tr("Dismiss"));
        QObject::connect(b, &QToolButton::clicked, this, [this] { m_owner->drop(this); });
        return b;
    }
    void paintIcon()
    {
        const Glyph g = message.tone == Tone::Success ? Glyph::Check
                      : message.tone == Tone::Danger || message.tone == Tone::Warning ? Glyph::Alert : Glyph::Info;
        m_icon->setPixmap(glyphPixmap(g, 18, toneColor(message.tone, window()->palette()), devicePixelRatioF()));
    }

    QLabel *m_icon;
    Banner *m_owner;
    QTimer m_timer;
};

Banner::Banner(QWidget *parent) : QWidget(parent), m_layout(new QVBoxLayout(this))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(Metrics::Small);
    hide();
}

void Banner::say(const Message &m)
{
    clear(m.key);
    if (m.text.isEmpty()) return;
    while (m_rows.size() >= kMost) drop(m_rows.last());
    auto *r = new Row(m, this);
    m_rows.prepend(r);
    m_layout->insertWidget(0, r);
    r->show();
    if (m.tone == Tone::Success && m_fade > 0) r->fadeAfter(m_fade);
    show();
    QAccessibleEvent spoken(this, QAccessible::Alert);
    setAccessibleName(m.text);
    QAccessible::updateAccessibility(&spoken);
}

void Banner::clear(const QString &key)
{
    const auto rows = m_rows;
    for (Row *r : rows) if (r->message.key == key) drop(r);
}

QString Banner::text() const { return m_rows.isEmpty() ? QString() : m_rows.first()->message.text; }
Tone Banner::tone() const { return m_rows.isEmpty() ? Tone::None : m_rows.first()->message.tone; }

void Banner::drop(Row *r)
{
    if (!m_rows.removeOne(r)) return;
    m_layout->removeWidget(r);
    r->hide();
    r->deleteLater();   // it may be the sender
    setAccessibleName(text());
    setVisible(!m_rows.isEmpty());
}

} // namespace updraft::ui_style

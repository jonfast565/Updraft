#include "updraft/ui_style/NotificationPrefs.h"

#include <QLabel>
#include <QVBoxLayout>

namespace updraft::ui_style {

NotificationPrefs::NotificationPrefs(notify::Notifier *notifier, QWidget *parent)
    : QWidget(parent), m_notifier(notifier), m_mute(new QCheckBox(tr("Mute all notifications")))
{
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    m_mute->setAccessibleName(tr("Mute all notifications"));
    l->addWidget(m_mute);
    connect(m_mute, &QCheckBox::toggled, notifier, &notify::Notifier::setMuted);
    for (const notify::NotificationCategory &c : notifier->categories()) {
        auto *box = new QCheckBox(c.title);
        box->setAccessibleName(c.title);
        box->setToolTip(c.description);
        m_boxes.insert(c.id, box);
        l->addWidget(box);
        if (!c.description.isEmpty()) {
            auto *hint = new QLabel(c.description);
            hint->setProperty("muted", true);
            hint->setWordWrap(true);
            hint->setContentsMargins(24, 0, 0, 4);
            l->addWidget(hint);
        }
        connect(box, &QCheckBox::toggled, notifier, [notifier, id = c.id](bool on) { notifier->setEnabled(id, on); });
    }
    connect(notifier, &notify::Notifier::changed, this, &NotificationPrefs::sync);
    sync();
}

void NotificationPrefs::sync()
{
    const QSignalBlocker b(m_mute);
    m_mute->setChecked(m_notifier->muted());
    for (auto it = m_boxes.cbegin(); it != m_boxes.cend(); ++it) {
        const QSignalBlocker bb(it.value());
        it.value()->setChecked(m_notifier->enabled(it.key()));
        it.value()->setEnabled(!m_notifier->muted());
    }
}

} // namespace updraft::ui_style

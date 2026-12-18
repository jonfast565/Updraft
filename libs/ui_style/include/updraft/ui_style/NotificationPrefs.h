#pragma once
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/Export.h"

#include <QCheckBox>
#include <QWidget>

namespace updraft::ui_style {

// "Mute everything" plus one switch per category. Shared by the agent window and the fleet console's Settings page.
class UPDRAFT_UI_STYLE_EXPORT NotificationPrefs : public QWidget {
    Q_OBJECT
public:
    explicit NotificationPrefs(notify::Notifier *notifier, QWidget *parent = nullptr);
    QCheckBox *muteBox() const { return m_mute; }
    QCheckBox *categoryBox(const QString &id) const { return m_boxes.value(id); }

private:
    void sync();
    notify::Notifier *m_notifier;
    QCheckBox *m_mute;
    QHash<QString, QCheckBox *> m_boxes;
};

} // namespace updraft::ui_style

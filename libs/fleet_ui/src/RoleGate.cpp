#include "updraft/fleet_ui/RoleGate.h"

#include <QEvent>

namespace updraft::fleet_ui {

QString RoleGate::why(const char *role) const
{
    if (!m_session) return {};
    if (!m_session->owes.empty()) return QStringLiteral("Finish setting up your account first.");
    return QStringLiteral("Needs the %1 role. You are signed in as %2.").arg(QString::fromLatin1(role), QString::fromStdString(m_session->role));
}

void RoleGate::add(QWidget *control, const char *role)
{
    if (!control || m_controls.contains(control)) return;
    m_controls.insert(control, {role, control->isEnabledTo(control->parentWidget()), false, {}});
    control->installEventFilter(this);
    connect(control, &QObject::destroyed, this, [this](QObject *o) { m_controls.remove(o); });
    apply(control, m_controls[control]);
}

void RoleGate::cover(QWidget *page, const char *role, const QList<QWidget *> &except)
{
    for (QPushButton *b : page->findChildren<QPushButton *>())
        if (!except.contains(b)) add(b, role);
}

void RoleGate::setSession(const std::optional<fleet_client::Session> &session)
{
    m_session = session;
    for (auto it = m_controls.begin(); it != m_controls.end(); ++it) apply(static_cast<QWidget *>(it.key()), *it);
}

void RoleGate::apply(QWidget *w, Held &h)
{
    const bool hold = !may(h.role);
    if (hold && !h.held) {
        h.wanted = w->isEnabledTo(w->parentWidget());
        h.toolTip = w->toolTip();
    }
    if (hold) {
        h.held = true;
        w->setToolTip(why(h.role));
        w->setAccessibleDescription(why(h.role));
        w->setEnabled(false);
    } else if (h.held) {
        h.held = false;
        w->setToolTip(h.toolTip);
        w->setAccessibleDescription({});
        w->setEnabled(h.wanted);
    }
}

// A page enabled its control: noted for later, and held back again.
bool RoleGate::eventFilter(QObject *o, QEvent *e)
{
    const auto it = e->type() == QEvent::EnabledChange ? m_controls.find(o) : m_controls.end();
    auto *w = static_cast<QWidget *>(o);
    if (it != m_controls.end() && it->held && w->isEnabledTo(w->parentWidget())) {
        it->wanted = true;
        w->setEnabled(false);
    }
    return QObject::eventFilter(o, e);
}

} // namespace updraft::fleet_ui

#include "updraft/fleet_ui/DialogHost.h"
#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui {

DialogHost::~DialogHost()
{
    for (const auto &w : std::as_const(m_kept)) delete w.data();
}

void DialogHost::place(QDialog *d) const
{
    if (m_widget || !m_window) return;
    if (d->styleSheet().isEmpty()) d->setStyleSheet(ui_style::styleSheet(d->palette()));
    d->setWindowModality(Qt::ApplicationModal);
    d->winId();   // makes its window
    d->windowHandle()->setTransientParent(m_window);
}

int DialogHost::exec(QDialog &d) const
{
    place(&d);
    return d.exec();
}

void DialogHost::keep(QWidget *window)
{
    if (window->parentWidget()) return;   // that one deletes it
    m_kept.removeAll(QPointer<QWidget>());
    m_kept << window;
}

} // namespace updraft::fleet_ui

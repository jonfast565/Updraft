#include "updraft/setup_ui/SetupWindow.h"

#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::setup_ui
{

SetupWindow::SetupWindow(setup::SetupSession& session, Mode mode, QObject* parent)
    : QObject(parent),
      m_wizard(session, mode)
{
    quick_style::Theme::brand(&m_engine, m_wizard.accent());
    m_window =
        m_engine.window("Updraft.Setup", "SetupMain", { { QStringLiteral("wizard"), QVariant::fromValue(&m_wizard) } });
    m_window->setIcon(icon());
}

SetupWindow::~SetupWindow() = default;

// It installs other publishers' software, so it carries no mark of ours.
QIcon SetupWindow::icon() const
{
    if (m_wizard.hasIcon())
    {
        return QIcon(QPixmap::fromImage(m_wizard.icon()));
    }

    QIcon icon;

    for (const int px : { 16, 32, 64, 128 })
    {
        icon.addPixmap(ui_style::installerMark(px, 1.0, m_wizard.accent()));
    }

    return icon;
}

void SetupWindow::show()
{
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

} // namespace updraft::setup_ui

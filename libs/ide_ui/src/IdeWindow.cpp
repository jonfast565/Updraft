#include "updraft/ide_ui/IdeWindow.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/setup_ui/SetupWindow.h"
#include "updraft/ui_style/Icons.h"

#include <QCoreApplication>
#include <QFileOpenEvent>

namespace updraft::ide_ui
{

IdeWindow::IdeWindow(QSettings* settings, QObject* parent)
    : QObject(parent),
      m_tabs(settings),
      m_window(quick_style::Engine::shared().window("Updraft.Ide", "IdeMain",
                                                    { { QStringLiteral("docs"), QVariant::fromValue(&m_tabs) } }))
{
    m_window->setIcon(ui_style::ideIcon());
    quick_style::WindowPlace::keep(settings, "windows/ide", *m_window);
    connect(m_window.get(), SIGNAL(quitAsked()), this, SIGNAL(quitRequested())); // declared in the QML
    connect(&m_tabs, &IdeTabs::previewEnding, this,
            [this](const IdeDesk* desk)
            {
                if (desk == m_previewed)
                {
                    m_preview.reset();
                }
            });
    connect(&m_tabs, &IdeTabs::previewMade, this, &IdeWindow::showPreview);
    connect(m_window.get(), &QWindow::visibleChanged, this,
            [this](bool shown)
            {
                if (!shown && m_preview)
                {
                    m_preview->window()->hide();
                }
            });
}

IdeWindow::~IdeWindow() = default;

void IdeWindow::show()
{
    quick_style::WindowPlace::bring(*m_window);
}

void IdeWindow::showPreview(IdeDesk* desk)
{
    m_previewed = desk;
    m_preview = std::make_unique<setup_ui::SetupWindow>(*desk->session(), setup_ui::Mode::Install);
    m_preview->wizard()->setTitle(tr("Preview: nothing is installed"));
    m_preview->show();
}

void IdeWindow::takeFiles()
{
    qApp->installEventFilter(this);
}

bool IdeWindow::eventFilter(QObject* watched, QEvent* e)
{
    if (e->type() != QEvent::FileOpen)
    {
        return QObject::eventFilter(watched, e);
    }

    m_tabs.open(static_cast<QFileOpenEvent*>(e)->file());
    return true;
}

} // namespace updraft::ide_ui

#include "updraft/people_ui/SavedRoot.h"

#include "updraft/keys/KeyRing.h"
#include "updraft/ui_style/Theme.h"

#include <QFileDialog>

namespace updraft::fleet_ui
{

using keys::KeyRing;

SavedRoot::SavedRoot(QObject* parent)
    : QObject(parent),
      m_pick(
          []
          {
              return QFileDialog::getSaveFileName(nullptr, tr("Copy of the main key"), QStringLiteral("root.key"));
          })
{}

int SavedRoot::tone() const
{
    return int(m_copied && m_problem.isEmpty() ? ui_style::Tone::Warning : ui_style::Tone::Danger);
}

void SavedRoot::look()
{
    std::string why;

    KeyRing::shared().forgetOldRoot(&why);
    show(why);
}

void SavedRoot::show(const std::string& problem)
{
    const auto root = KeyRing::shared().savedRoot();

    m_problem = QString::fromStdString(problem);
    m_copied = root && root->copied;

    const int days = root ? int(std::chrono::ceil<std::chrono::days>(root->left).count()) : 0;
    if (!root)
    {
        m_text.clear();
    }
    else if (!root->copied)
    {
        m_text = tr("This computer has the only known copy of the main key.");
    }
    else if (days <= 0)
    {
        m_text = tr("The saved main key is still on this computer. Its time is up.");
    }
    else
    {
        m_text = days == 1 ? tr("The main key is saved on this computer for one more day.")
                           : tr("The main key is saved on this computer for %1 more days.").arg(days);
    }

    emit changed();
}

void SavedRoot::saveCopy()
{
    const QString file = m_pick();
    if (!file.isEmpty())
    {
        show(KeyRing::shared().copyRootTo(file.toStdString()));
    }
}

void SavedRoot::forget()
{
    const auto removeRoot = [this]
    {
        std::string why;

        KeyRing::shared().removeRootKey(&why);
        show(why);
    };

    m_ask(
    {
        tr("Forget the main key?"),
        tr("After that, certificates are renewed only with its copy. Make sure that you can read it."), tr("Forget")
    },
          removeRoot);
}

} // namespace updraft::fleet_ui

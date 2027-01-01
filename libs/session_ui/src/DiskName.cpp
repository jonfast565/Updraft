#include "updraft/session_ui/DiskName.h"

#include "updraft/files/Names.h"
#include "updraft/session_ui/DiskFolder.h"
#include "updraft/session_ui/DiskWords.h"

#include <utility>

namespace updraft::fleet_ui
{

using files::Names;
using files::Operation;
using Kind = Operation::Kind;

DiskName::DiskName(const DiskFolder& folder, Given given, Check check, QObject* parent)
    : QObject(parent),
      m_folder(folder),
      m_given(std::move(given)),
      m_check(std::move(check))
{}

QString DiskName::title() const
{
    return m_path.empty() ? tr("New folder") : tr("Rename %1").arg(DiskWords::shown(Names::last(m_path)));
}

QString DiskName::verb() const
{
    return m_path.empty() ? tr("Make") : tr("Rename");
}

void DiskName::setText(const QString& text)
{
    m_text = text;

    if (can())
    {
        m_check(wanted());
    }

    emit changed();
}

std::string DiskName::wanted() const
{
    return Names::join(m_path.empty() ? m_folder.path().toStdString() : Names::folderOf(m_path), name());
}

bool DiskName::can() const
{
    return Names::part(name()) && (m_system != "windows" || Names::windowsPart(name()));
}

void DiskName::known(const std::string& path, bool there)
{
    if (there)
    {
        m_taken = path;
    }
    else if (m_taken == path)
    {
        m_taken.clear();
    }

    emit changed();
}

QString DiskName::problem() const
{
    const std::string text = name();
    const std::string now = Names::last(m_path);

    if (text.empty() || text == now)
    {
        return tr("A new name is needed.");
    }

    if (!can())
    {
        return tr("That can't be a name there.");
    }

    // another spelling of its own name is no clash
    return m_taken == wanted() && Names::folded(text) != Names::folded(now) ? tr("There is one with that name already.")
                                                                            : QString();
}

void DiskName::ask(const std::string& path, const std::string& system)
{
    m_path = path;
    m_taken.clear();
    m_system = system;
    setText(QString::fromStdString(Names::last(path)));
    emit asked();
}

void DiskName::give()
{
    if (!problem().isEmpty())
    {
        return;
    }

    Operation op;
    op.kind = m_path.empty() ? Kind::MakeFolder : Kind::Rename;
    op.paths = { m_path.empty() ? wanted() : m_path };
    op.to = m_path.empty() ? std::string() : name();

    m_given(op);
}

} // namespace updraft::fleet_ui

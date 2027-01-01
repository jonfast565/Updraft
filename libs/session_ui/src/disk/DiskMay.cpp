#include "DiskMay.h"

#include "updraft/files/Names.h"
#include "updraft/files/Operation.h"
#include "updraft/session_ui/DiskWords.h"

#include <algorithm>
#include <set>

namespace updraft::fleet_ui
{

using files::Entry;
using files::Names;
using files::Operation;

// From different folders, as a search finds them: in one folder they would be one file.
bool DiskMay::sameNames(const std::vector<Entry>& some)
{
    std::set<std::string> names;

    const auto isNew = [&names](const Entry& e)
    {
        return names.insert(Names::folded(Names::last(e.name))).second;
    };

    return !std::ranges::all_of(some, isNew);
}

QString DiskMay::whyNotHave(const std::vector<Entry>& some) const
{
    const auto can = [](const Entry& e)
    {
        return e.usable && (e.kind == Entry::Kind::File || e.kind == Entry::Kind::Folder);
    };

    return !m_host.live()                    ? tr("Nothing is connected.")
           : some.empty()                    ? tr("Choose files or folders first.")
           : some.size() > Operation::kPaths ? DiskWords::reason("too-many")
           : sameNames(some)                 ? tr("Two of these have the same name. Take them one after the other.")
           : std::ranges::all_of(some, can)  ? QString()
                                             : tr("Only files and folders can be got.");
}

QString DiskMay::whyNotGet() const
{
    return whyNotHave(m_host.folder().picked());
}

QString DiskMay::whyNotDownload() const
{
    const Entry* one = m_host.folder().find(m_host.folder().chosen());

    return whyNotHave(one ? std::vector<Entry>{ *one } : std::vector<Entry>());
}

QString DiskMay::whyNotChange() const
{
    return !m_host.live()            ? tr("Nothing is connected.")
           : m_host.welcome().change ? QString()
                                     : tr("This session is only to look and get.");
}

QString DiskMay::whyNotPut() const
{
    const QString why = whyNotChange();

    return !why.isEmpty()                     ? why
           : m_host.folder().path().isEmpty() ? tr("Open a folder first.")
           : m_host.folder().results()        ? tr("Go back to the folder first.")
                                              : QString();
}

QString DiskMay::whyNotTake() const
{
    const std::vector<Entry> some = m_host.folder().picked();

    const auto isFixed = [](const Entry& e)
    {
        return !e.usable || e.kind == Entry::Kind::Volume;
    };

    const QString why = m_host.folder().results() ? whyNotChange() : whyNotPut();

    return !why.isEmpty()                       ? why
           : sameNames(some)                    ? tr("Two of these have the same name. Take them one after the other.")
           : some.empty()                       ? tr("Choose files or folders first.")
           : some.size() > Operation::kPaths    ? DiskWords::reason("too-many")
           : std::ranges::any_of(some, isFixed) ? tr("One of these has a name that can't be written here.")
                                                : QString();
}

QString DiskMay::whyNotRename() const
{
    const QString why = whyNotTake();

    return m_host.folder().results()                               ? whyNotPut()
           : why.isEmpty() && m_host.folder().picked().size() != 1 ? tr("One at a time.")
                                                                   : why;
}

QString DiskMay::whyNotCopyHere(const std::vector<std::string>& carried) const
{
    const QString why = whyNotPut();

    return why.isEmpty() && !carried.empty() && Names::folderOf(carried[0]) == m_host.folder().path().toStdString()
               ? tr("They are in this folder already.")
               : why;
}

} // namespace updraft::fleet_ui

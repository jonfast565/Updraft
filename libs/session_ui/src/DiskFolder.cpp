#include "updraft/session_ui/DiskFolder.h"

#include "updraft/files/Names.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Icons.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;

QVariantList DiskFolder::columns()
{
    const auto column = [](const QString& text, int chars)
    {
        return QVariantMap{ { "text", text }, { "chars", chars } };
    };

    return { column(tr("Name"), 34), column(tr("Size"), 10), column(tr("Changed"), 17), column(tr("Kind"), 16) };
}

DiskFolder::State DiskFolder::state() const
{
    if (!m_loaded)
    {
        return Loading;
    }

    if (m_all.empty())
    {
        return m_failed ? Failed : Empty;
    }

    return m_rows.empty() ? NoMatch : Filled;
}

void DiskFolder::setSearch(const QString& text)
{
    if (std::exchange(m_search, text) != text)
    {
        show();
    }
}

void DiskFolder::setHidden(bool on)
{
    if (std::exchange(m_hidden, on) != on)
    {
        show();
    }
}

void DiskFolder::sortBy(int column)
{
    m_down = column == m_sort ? !m_down : column == Size || column == Changed; // the largest and the newest matter
    m_sort = column;
    show();
}

void DiskFolder::choose(const QString& key)
{
    m_chosen = key;
    emit changed();
}

void DiskFolder::tick(const QString& key)
{
    const Entry* one = find(key);
    if (!one || !one->usable)
    {
        return;
    }

    if (!m_ticked.remove(key))
    {
        m_ticked.insert(key);
    }

    ticksChanged();
}

bool DiskFolder::allTicked() const
{
    const auto isTicked = [this](int at)
    {
        return !m_all[std::size_t(at)].usable || m_ticked.contains(keyOf(m_all[std::size_t(at)]));
    };

    return !m_ticked.isEmpty() && std::ranges::all_of(m_rows, isTicked);
}

void DiskFolder::tickAll()
{
    const bool none = allTicked();

    m_ticked.clear();

    for (const int at : m_rows)
    {
        const Entry& one = m_all[std::size_t(at)];
        if (!none && one.usable)
        {
            m_ticked.insert(keyOf(one));
        }
    }

    ticksChanged();
}

void DiskFolder::ticksChanged()
{
    if (!m_rows.empty())
    {
        emit dataChanged(index(0), index(int(m_rows.size()) - 1), { Ticked });
    }

    emit changed();
}

QString DiskFolder::about() const
{
    const std::vector<Entry> some = picked();

    if (some.empty())
    {
        return {};
    }

    if (some.size() == 1)
    {
        const Entry& one = some[0];
        const QString name = DiskWords::shown(pathOf(one));

        return one.kind == Entry::Kind::Link ? tr("%1, a link to %2").arg(name, DiskWords::shown(one.target)) : name;
    }

    std::uint64_t bytes = 0;
    int folders = 0;

    for (const Entry& e : some)
    {
        bytes += e.kind == Entry::Kind::File ? e.size : 0;
        folders += e.kind == Entry::Kind::Folder;
    }

    return folders ? tr("%1 ticked, %2 of them folders").arg(some.size()).arg(folders)
                   : tr("%1 ticked, %2").arg(QString::number(some.size()), QtText::bytesIec(double(bytes)));
}

void DiskFolder::load(const std::string& path)
{
    const bool same = m_loaded && path == m_path;
    if (same)
    {
        return; // what is there stays until the new list has come
    }

    beginResetModel();
    m_path = path;
    m_all.clear();
    m_rows.clear();
    m_places.clear();
    m_ticked.clear();
    m_chosen.clear();
    m_search.clear();
    m_note.clear();
    m_loaded = m_failed = false;
    endResetModel();
    emit changed();
}

void DiskFolder::put(std::vector<Entry> all, const QString& why, bool isAll)
{
    m_all = std::move(all);
    m_loaded = true;
    m_failed = !isAll && m_all.empty();
    m_note = why;
    m_places.clear();
    m_places.reserve(qsizetype(m_all.size()));

    for (std::size_t i = 0; i < m_all.size(); ++i)
    {
        m_places.insert(keyOf(m_all[i]), int(i));
    }

    const auto isGone = [this](const QString& key)
    {
        return !m_places.contains(key);
    };

    m_ticked.removeIf(isGone);

    if (isGone(m_chosen))
    {
        m_chosen.clear();
    }

    show();
}

void DiskFolder::clear()
{
    m_loaded = false;
    load({});
}

std::string DiskFolder::pathOf(const Entry& entry) const
{
    return entry.kind == Entry::Kind::Volume || m_path.empty() ? entry.name : files::Names::join(m_path, entry.name);
}

std::vector<Entry> DiskFolder::picked() const
{
    std::vector<Entry> out;

    if (m_ticked.isEmpty())
    {
        if (const Entry* one = find(m_chosen))
        {
            out.push_back(*one);
        }

        return out;
    }

    for (const Entry& e : m_all)
    {
        if (m_ticked.contains(keyOf(e)))
        {
            out.push_back(e);
        }
    }

    return out;
}

const Entry* DiskFolder::find(const QString& key) const
{
    const auto it = m_places.find(key);

    return it == m_places.end() ? nullptr : &m_all[std::size_t(*it)];
}

bool DiskFolder::has(const std::string& name) const
{
    const auto isIt = [want = files::Names::folded(name)](const Entry& e)
    {
        return files::Names::folded(e.name) == want;
    };

    return std::ranges::any_of(m_all, isIt);
}

int DiskFolder::rowOf(const QString& key) const
{
    const auto it = m_places.find(key);

    if (it == m_places.end())
    {
        return -1;
    }

    const auto row = std::ranges::find(m_rows, *it);

    return row == m_rows.end() ? -1 : int(row - m_rows.begin());
}

QString DiskFolder::kindOf(const Entry& e)
{
    switch (e.kind)
    {
    case Entry::Kind::Folder:
        return tr("Folder");
    case Entry::Kind::Link:
        return tr("Link");
    case Entry::Kind::Other:
        return tr("Not a file");
    case Entry::Kind::Volume:
        return tr("Disk");
    case Entry::Kind::File:
        break;
    }

    const std::size_t dot = e.name.rfind('.');
    const QString ending = dot == std::string::npos || dot == 0 || e.name.size() - dot > 9
                               ? QString()
                               : DiskWords::shown(e.name.substr(dot + 1)).toUpper();

    return ending.isEmpty() ? tr("File") : tr("%1 file").arg(ending);
}

int DiskFolder::glyphOf(const Entry& e)
{
    using ui_style::Glyph;

    return int(e.kind == Entry::Kind::Folder   ? Glyph::Folder
               : e.kind == Entry::Kind::File   ? Glyph::Script
               : e.kind == Entry::Kind::Link   ? Glyph::Forward
               : e.kind == Entry::Kind::Volume ? Glyph::Computer
                                               : Glyph::Lock);
}

QStringList DiskFolder::cells(const Entry& e) const
{
    return
    {
        DiskWords::shown(e.name), e.kind == Entry::Kind::File ? QtText::bytesIec(double(e.size)) : QString(),
        e.changed ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(e.changed), QLocale::ShortFormat)
                  : QString(),
        kindOf(e)
    };
}

bool DiskFolder::wanted(const Entry& e) const
{
    const QString want = m_search.trimmed();

    return (m_hidden || !e.hidden) &&
           (want.isEmpty() || QString::fromStdString(e.name).contains(want, Qt::CaseInsensitive));
}

// Folders first, as everywhere but on a Mac; then by the column, and what is equal by its name.
void DiskFolder::show()
{
    QCollator words;

    words.setNumericMode(true);
    words.setCaseSensitivity(Qt::CaseInsensitive);

    struct Ranked
    {
        int at;
        bool file;
        double number;
        QString kind;
        QCollatorSortKey name;
    };

    std::vector<Ranked> some;

    for (std::size_t i = 0; i < m_all.size(); ++i)
    {
        const Entry& e = m_all[i];

        if (!wanted(e))
        {
            continue;
        }

        some.push_back(
        {
            int(i), e.kind != Entry::Kind::Folder && e.kind != Entry::Kind::Volume,
            m_sort == Size      ? double(e.size)
            : m_sort == Changed ? double(e.changed)
                                : 0,
            m_sort == Kind ? kindOf(e) : QString(), words.sortKey(QString::fromStdString(e.name))
        });
    }

    const auto isBefore = [this](const Ranked& a, const Ranked& b)
    {
        if (a.file != b.file)
        {
            return b.file;
        }

        const int order = a.number != b.number ? (a.number < b.number ? -1 : 1) : a.kind.compare(b.kind);

        return order != 0 ? (m_down ? order > 0 : order < 0)
                          : (m_down && m_sort == Name ? b.name.compare(a.name) < 0 : a.name.compare(b.name) < 0);
    };

    std::ranges::stable_sort(some, isBefore);
    beginResetModel();
    m_rows.clear();

    for (const Ranked& r : some)
    {
        m_rows.push_back(r.at);
    }

    endResetModel();
    emit changed();
}

QHash<int, QByteArray> DiskFolder::roleNames() const
{
    return
    {
        { Key, "key" },
        { Cells, "cells" },
        { Glyph, "glyph" },
        { Ticked, "ticked" },
        { Faint, "faint" },
        { IsFolder, "folder" }
    };
}

QVariant DiskFolder::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= int(m_rows.size()))
    {
        return {};
    }

    const Entry& one = m_all[std::size_t(m_rows[std::size_t(index.row())])];
    switch (role)
    {
    case Key:
        return keyOf(one);
    case Cells:
        return cells(one);
    case Glyph:
        return glyphOf(one);
    case Ticked:
        return m_ticked.contains(keyOf(one));
    case Faint:
        return one.hidden || !one.usable || one.kind == Entry::Kind::Other;
    case IsFolder:
        return one.kind == Entry::Kind::Folder || one.kind == Entry::Kind::Volume;
    default:
        return {};
    }
}

} // namespace updraft::fleet_ui

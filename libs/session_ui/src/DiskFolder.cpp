#include "updraft/session_ui/DiskFolder.h"

#include "updraft/files/Names.h"
#include "updraft/files/Operation.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Icons.h"

#include <QDateTime>
#include <QLocale>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;

using M = files::Messages;

namespace
{

constexpr int kKept = 3; // pages on either side of those in sight

} // namespace

DiskFolder::DiskFolder(Ask ask, QObject* parent)
    : QAbstractListModel(parent),
      m_ask(std::move(ask))
{
    m_typing.setSingleShot(true);
    m_typing.setInterval(kPause);

    const auto onPause = [this]
    {
        if (std::exchange(m_search, m_typed) != m_typed)
        {
            reopen(0);
            emit changed();
        }
    };

    connect(&m_typing, &QTimer::timeout, this, onPause);
}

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
    if (!m_loaded || (m_searching && m_total == 0))
    {
        return Loading;
    }

    if (m_total > 0)
    {
        return Filled;
    }

    return m_failed ? Failed : m_results || m_any ? NoMatch : Empty;
}

files::Look DiskFolder::look() const
{
    files::Look look;

    look.folder = m_path;
    look.text = m_results ? std::string() : m_search.trimmed().left(int(files::Look::kText) / 4).toStdString();
    look.order = m_sort < 0 ? files::Look::Order::Found : files::Look::Order(m_sort);
    look.down = m_down;
    look.hidden = m_hidden || m_results;
    look.found = m_results;

    return look;
}

void DiskFolder::setSearch(const QString& text)
{
    if (std::exchange(m_typed, text) != text)
    {
        m_typing.start();
        emit changed();
    }
}

void DiskFolder::setHidden(bool on)
{
    if (std::exchange(m_hidden, on) != on)
    {
        reopen(-1, m_chosen);
        emit changed();
    }
}

void DiskFolder::sortBy(int column)
{
    m_down = column == m_sort ? !m_down : column == Size || column == Changed; // the largest and the newest matter
    m_sort = column;
    reopen(0, m_chosen);
    emit changed();
}

// Everything that is here is replaced once the answer has come. Until then it stays: nothing flickers.
void DiskFolder::reopen(int row, const QString& near)
{
    m_row = row;
    m_near = near;

    if (row >= 0)
    {
        m_first = m_last = row;
    }

    if (m_opening)
    {
        m_again = true;
        return;
    }

    if (m_loaded || m_fresh)
    {
        open();
    }
}

void DiskFolder::open()
{
    M::Page q;

    q.look = look();
    q.fresh = std::exchange(m_fresh, false);
    q.from = std::uint32_t(m_first / kPage * kPage);
    q.count = kPage;
    q.near = m_near.toStdString();

    m_wasFresh = m_wasFresh || q.fresh;
    m_again = false;
    m_asked.clear();
    m_opening = m_ask(q);
}

bool DiskFolder::take(const M::Paged& page, const QString& why)
{
    if (page.id == m_opening)
    {
        m_opening = 0;

        if (m_again)
        {
            open();
        }
        else
        {
            opened(page, why);
        }

        return true;
    }

    const auto asked = m_asked.extract(page.id);

    if (!asked)
    {
        return false;
    }

    const int number = asked.mapped();

    if (page.items.empty())
    {
        return true; // the next look at it asks again
    }

    m_pages[number] = page.items;

    const int first = number * kPage;
    const int last = std::min(m_total, first + int(page.items.size())) - 1;
    if (last >= first)
    {
        emit dataChanged(index(first), index(last));
    }

    gather(number);
    dropFar();

    if (const Entry* one = m_wantRow >= 0 ? at(m_wantRow) : nullptr)
    {
        choose(keyOf(*one));
    }

    more();

    return true;
}

void DiskFolder::opened(const M::Paged& page, const QString& why)
{
    const int total = int(page.total);

    if (page.items.empty() && total > 0)
    {
        m_first = m_last = total - 1; // it got shorter
        return open();
    }

    const int from = int(page.from) / kPage;
    const auto* near = page.at == M::Paged::kNone ? nullptr : &page.items[page.at - page.from];

    beginResetModel();
    m_loaded = true;
    m_failed = !why.isEmpty();
    m_note = why;
    m_total = total;
    m_any = page.all > 0;
    m_pages.clear();
    m_gather.clear();
    m_allTicked = false;
    m_wantRow = m_chosenRow = -1;

    if (total > 0)
    {
        m_pages[from] = page.items;
    }

    if (near)
    {
        m_chosen = keyOf(*near);
        m_one = *near;
        m_row = m_first = m_last = m_chosenRow = int(page.at);
    }
    else if (const Entry* one = find(m_chosen))
    {
        m_one = *one; // as it is now
    }

    endResetModel();

    if (m_row >= 0 && m_row < m_total)
    {
        emit placed(m_row);
    }

    m_row = -1;
    m_near.clear();

    if (std::exchange(m_wasFresh, false))
    {
        emit read();
    }

    emit changed();
    more();
}

bool DiskFolder::lacks(int page) const
{
    const int rows = std::min(kPage, m_total - page * kPage);
    const auto it = m_pages.find(page);

    return page >= 0 && rows > 0 && (it == m_pages.end() || int(it->second.size()) < rows);
}

void DiskFolder::ask(int page)
{
    const auto isIt = [page](const auto& one)
    {
        return one.second == page;
    };

    // two at a time: who scrolls fast has gone on when the others would come
    if (m_opening || m_asked.size() >= 2 || !lacks(page) || std::ranges::any_of(m_asked, isIt))
    {
        return;
    }

    M::Page q;

    q.look = look();
    q.from = std::uint32_t(page * kPage);
    q.count = kPage;

    if (const std::uint32_t id = m_ask(q))
    {
        m_asked[id] = page;
    }
}

// What is in sight first, then what comes next to it.
void DiskFolder::more()
{
    const int first = m_first / kPage;
    const int last = m_last / kPage;

    for (int page = first; page <= last; ++page)
    {
        ask(page);
    }

    ask(last + 1);
    ask(first - 1);

    for (const int page : m_gather)
    {
        ask(page);
    }
}

void DiskFolder::dropFar()
{
    const auto isFar = [this](const auto& one)
    {
        return one.first < m_first / kPage - kKept || one.first > m_last / kPage + kKept;
    };

    std::erase_if(m_pages, isFar);
}

void DiskFolder::watch(int first, int last)
{
    m_first = std::clamp(first, 0, std::max(0, m_total - 1));
    m_last = std::clamp(last, m_first, std::max(0, m_total - 1));
    m_last = std::min(m_last, m_first + 2 * kPage); // no screen is that high

    dropFar();
    more();
}

int DiskFolder::loaded() const
{
    int rows = 0;

    for (const auto& [number, page] : m_pages)
    {
        rows += int(page.size());
    }

    return rows;
}

const Entry* DiskFolder::at(int row) const
{
    const auto it = row < 0 || row >= m_total ? m_pages.end() : m_pages.find(row / kPage);
    const std::size_t in = std::size_t(row % kPage);

    return it == m_pages.end() || in >= it->second.size() ? nullptr : &it->second[in];
}

void DiskFolder::choose(const QString& key)
{
    const Entry* one = find(key);

    if (!one)
    {
        return;
    }

    const Entry chosen = *one; // it may be the one that is chosen already
    const int row = rowOf(key);

    m_chosen = key;
    m_one = chosen;
    m_chosenRow = row;
    m_wantRow = -1;
    emit changed();
}

void DiskFolder::chooseRow(int row)
{
    if (const Entry* one = at(row))
    {
        return choose(keyOf(*one));
    }

    m_wantRow = row;
    watch(row, row);
}

void DiskFolder::tick(const QString& key)
{
    const Entry* one = find(key);

    if (!one || !one->usable)
    {
        return;
    }

    const Entry ticked = *one;
    if (m_ticked.remove(key) == 0)
    {
        m_ticked.insert(key, ticked);
    }

    m_allTicked = false;
    m_gather.clear();
    ticksChanged();
}

bool DiskFolder::allTicked() const
{
    return m_total > 0 && (m_allTicked || m_ticked.size() == m_total);
}

// More than that no operation takes, and a whole folder can be taken itself.
QString DiskFolder::whyNotAll() const
{
    const int most = int(files::Operation::kPaths);

    return m_total > most
               ? tr("More than %1 can't be ticked at once. Take the folder itself.").arg(QLocale().toString(most))
               : QString();
}

void DiskFolder::tickAll()
{
    const bool none = allTicked();

    m_ticked.clear();
    m_allTicked = false;
    m_gather.clear();

    if (none || !whyNotAll().isEmpty())
    {
        return ticksChanged();
    }

    for (int page = 0; page * kPage < m_total; ++page)
    {
        m_gather.insert(page);
    }

    for (const int page : std::set<int>(m_gather))
    {
        if (!lacks(page))
        {
            gather(page);
        }
    }

    ticksChanged();
    more();
}

void DiskFolder::gather(int page)
{
    if (m_gather.erase(page) == 0)
    {
        return;
    }

    for (const Entry& e : m_pages[page])
    {
        if (e.usable)
        {
            m_ticked.insert(keyOf(e), e);
        }
    }

    m_allTicked = m_gather.empty();
    ticksChanged();
}

void DiskFolder::ticksChanged()
{
    if (m_total > 0)
    {
        emit dataChanged(index(0), index(m_total - 1), { Ticked });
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

void DiskFolder::reset()
{
    beginResetModel();
    m_total = 0;
    m_any = false;
    m_pages.clear();
    m_asked.clear();
    m_opening = 0;
    m_again = m_fresh = m_wasFresh = false;
    m_first = m_last = 0;
    m_row = m_wantRow = m_chosenRow = -1;
    m_near.clear();
    m_gather.clear();
    m_allTicked = false;
    m_ticked.clear();
    m_chosen.clear();
    m_typing.stop();
    m_typed.clear();
    m_search.clear();
    m_note.clear();

    if (m_results)
    {
        m_sort = m_sortBefore;
        m_down = m_downBefore;
    }

    m_loaded = m_failed = m_results = m_searching = false;
    endResetModel();
}

void DiskFolder::load(const std::string& path, const QString& near)
{
    if (!m_loaded || m_results || path != m_path)
    {
        reset();
        m_path = path;
    }

    m_fresh = true;
    reopen(-1, near);
    emit changed();
}

void DiskFolder::clear()
{
    reset();
    m_path.clear();
    emit changed();
}

QString DiskFolder::found() const
{
    const QString looked = QLocale().toString(qulonglong(m_looked));
    const QString count = QLocale().toString(m_count);

    return !m_results    ? QString()
           : m_searching ? tr("Searching here and below: %1 looked at, %2 found.").arg(looked, count)
                         : tr("%1 found here and below, of %2 looked at.").arg(count, looked);
}

void DiskFolder::beginSearch(const QString& text)
{
    reset();
    m_sortBefore = m_sort;
    m_downBefore = m_down;
    m_sort = -1;
    m_down = false;
    m_typed = m_search = text;
    m_results = m_searching = m_loaded = true;
    m_count = 0;
    m_looked = 0;
    emit changed();
}

// As they are found they stand one below the other, and nothing that is in sight moves.
void DiskFolder::addFound(std::uint32_t count, std::uint64_t looked)
{
    m_looked = looked;
    m_count = count;

    if (m_sort >= 0 && int(count) > m_total)
    {
        reopen(-1);
    }
    else if (int(count) > m_total)
    {
        beginInsertRows({}, m_total, int(count) - 1);
        m_total = int(count);
        endInsertRows();
        more();
    }

    emit changed();
}

void DiskFolder::endSearch(const QString& why)
{
    m_searching = false;
    m_failed = !why.isEmpty() && m_count == 0;
    m_note = why;
    emit changed();
}

void DiskFolder::forget(const QSet<QString>& gone)
{
    const auto isGone = [&](const Entry& e)
    {
        return gone.contains(QString::fromStdString(pathOf(e)));
    };

    const auto isTickGone = [&](const QMap<QString, Entry>::iterator& it)
    {
        return isGone(it.value());
    };

    m_ticked.removeIf(isTickGone);

    if (!m_chosen.isEmpty() && isGone(m_one))
    {
        m_chosen.clear();
        m_chosenRow = -1;
    }

    ticksChanged();
}

std::string DiskFolder::pathOf(const Entry& entry) const
{
    return entry.kind == Entry::Kind::Volume || m_path.empty() ? entry.name : files::Names::join(m_path, entry.name);
}

std::vector<Entry> DiskFolder::picked() const
{
    if (!m_ticked.isEmpty())
    {
        return { m_ticked.begin(), m_ticked.end() };
    }

    return m_chosen.isEmpty() ? std::vector<Entry>() : std::vector<Entry>{ m_one };
}

std::vector<std::string> DiskFolder::pickedPaths() const
{
    std::vector<std::string> out;

    for (const Entry& e : picked())
    {
        out.push_back(pathOf(e));
    }

    return out;
}

std::vector<std::string> DiskFolder::held() const
{
    std::vector<std::string> out;

    for (const Entry& e : m_ticked)
    {
        out.push_back(pathOf(e));
    }

    if (!m_chosen.isEmpty() && !m_ticked.contains(m_chosen))
    {
        out.push_back(pathOf(m_one));
    }

    return out;
}

const Entry* DiskFolder::find(const QString& key) const
{
    if (key.isEmpty())
    {
        return nullptr;
    }

    const auto isIt = [name = key.toStdString()](const Entry& e)
    {
        return e.name == name;
    };

    for (const auto& [number, page] : m_pages)
    {
        if (const auto it = std::ranges::find_if(page, isIt); it != page.end())
        {
            return &*it;
        }
    }

    if (const auto it = m_ticked.find(key); it != m_ticked.end())
    {
        return &*it;
    }

    return key == m_chosen ? &m_one : nullptr;
}

// Of the chosen one also when its page is not here any more.
int DiskFolder::rowOf(const QString& key) const
{
    if (m_wantRow >= 0 && key == m_chosen)
    {
        return m_wantRow;
    }

    const auto isIt = [name = key.toStdString()](const Entry& e)
    {
        return e.name == name;
    };

    for (const auto& [number, page] : m_pages)
    {
        if (const auto it = std::ranges::find_if(page, isIt); it != page.end())
        {
            return number * kPage + int(it - page.begin());
        }
    }

    return !key.isEmpty() && key == m_chosen ? m_chosenRow : -1;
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

    const std::string name = files::Names::last(e.name);
    const std::size_t dot = name.rfind('.');
    const QString ending = dot == std::string::npos || dot == 0 || name.size() - dot > 9
                               ? QString()
                               : DiskWords::shown(name.substr(dot + 1)).toUpper();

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
    static const Entry kComing; // its page is on the way

    if (!index.isValid() || index.row() >= m_total)
    {
        return {};
    }

    const Entry* here = at(index.row());
    const Entry& one = here ? *here : kComing;
    switch (role)
    {
    case Key:
        return keyOf(one);
    case Cells:
        return here ? cells(one) : QStringList{ QStringLiteral("…"), {}, {}, {} };
    case Glyph:
        return glyphOf(one);
    case Ticked:
        return here && m_ticked.contains(keyOf(one));
    case Faint:
        return !here || one.hidden || !one.usable || one.kind == Entry::Kind::Other;
    case IsFolder:
        return here && (one.kind == Entry::Kind::Folder || one.kind == Entry::Kind::Volume);
    default:
        return {};
    }
}

} // namespace updraft::fleet_ui

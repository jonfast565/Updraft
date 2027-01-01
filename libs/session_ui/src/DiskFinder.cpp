#include "updraft/session_ui/DiskFinder.h"

#include "updraft/files/Look.h"
#include "updraft/files/Names.h"
#include "updraft/session_ui/DiskTree.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Icons.h"

#include <QLocale>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;
using files::Names;

namespace
{

constexpr QChar kMore = u'\n'; // in the key of a row for the others; no name that can be used has it

} // namespace

DiskFinder::DiskFinder(Asks asks, QObject* parent)
    : QObject(parent),
      m_asks(std::move(asks)),
      m_rows({ "text", "depth", "sign", "glyph" })
{
    m_pause.setSingleShot(true);
    m_pause.setInterval(kPause);
    connect(&m_pause, &QTimer::timeout, this, &DiskFinder::begin);
}

void DiskFinder::setText(const QString& text)
{
    if (std::exchange(m_text, text) == text)
    {
        return;
    }

    if (active())
    {
        m_pause.start();
    }
    else
    {
        begin();
    }

    emit changed();
}

void DiskFinder::begin()
{
    const std::string want = m_text.trimmed().left(int(files::Look::kText) / 4).toStdString(); // as UTF-8 it fits, too

    m_pause.stop();

    if (std::exchange(m_sought, want) == want && (m_finding || want.empty()))
    {
        emit changed();
        return;
    }

    const bool runs = m_finding != 0;

    forget();

    if (runs || !want.empty())
    {
        const std::uint32_t id = m_asks.find(want);

        m_finding = want.empty() ? 0 : id;
    }

    show();
    emit changed();
}

void DiskFinder::forget()
{
    m_finding = 0;
    m_looked = 0;
    m_count = 0;
    m_total = 0;
    m_more = m_stale = false;
    m_why.clear();
    m_pages.clear();
    m_coming.clear();
    m_asked.clear();
}

void DiskFinder::clear()
{
    setText({});
}

QString DiskFinder::state() const
{
    const QString looked = QLocale().toString(qulonglong(m_looked));
    const QString count = QLocale().toString(m_count);

    return !active()          ? QString()
           : searching()      ? tr("Searching: %1 looked at, %2 found").arg(looked, count)
           : !m_why.isEmpty() ? m_why
           : m_more           ? tr("%1 found, and there are more. Type a longer part of the name.").arg(count)
                              : tr("%1 found").arg(count);
}

void DiskFinder::setRoots(const std::vector<Entry>& roots)
{
    m_roots = roots;
    show();
}

void DiskFinder::found(const files::Messages::Found& found)
{
    if (!m_finding || found.id != m_finding)
    {
        return;
    }

    m_looked = found.looked;

    if (std::exchange(m_count, found.count) != found.count)
    {
        askAgain();
    }

    emit changed();
}

void DiskFinder::searched(std::uint32_t id, const std::string& code)
{
    if (!m_finding || id != m_finding)
    {
        return;
    }

    m_finding = 0;
    m_more = code == "more";
    m_why = m_more ? QString() : DiskWords::reason(QString::fromStdString(code));
    emit changed();
}

// Those that are shown, as they are by now.
void DiskFinder::askAgain()
{
    if (!m_asked.empty())
    {
        m_stale = true;
        return;
    }

    std::set<int> pages;

    for (const auto& [number, page] : m_pages)
    {
        pages.insert(number);
    }

    ask(pages.empty() ? std::set<int>{ 0 } : pages);
}

void DiskFinder::ask(const std::set<int>& pages)
{
    m_stale = false;
    m_coming.clear();

    for (const int number : pages)
    {
        files::Messages::Page q;

        q.look.found = true;
        q.look.folders = true;
        q.from = std::uint32_t(number * kPage);
        q.count = kPage;

        if (const std::uint32_t id = m_asks.page(q))
        {
            m_asked[id] = number;
        }
    }
}

bool DiskFinder::take(const files::Messages::Paged& page)
{
    const auto asked = m_asked.extract(page.id);

    if (!asked)
    {
        return false;
    }

    std::vector<std::string> paths;

    for (const Entry& e : page.items)
    {
        if (e.usable && Names::absolute(e.name))
        {
            paths.push_back(e.name);
        }
    }

    m_total = int(page.total);

    if (!paths.empty())
    {
        m_coming[asked.mapped()] = std::move(paths);
    }

    if (m_asked.empty())
    {
        m_pages = std::exchange(m_coming, {});
        show();

        if (m_stale)
        {
            askAgain();
        }
    }

    return true;
}

// One page more at an end, and the far one goes.
bool DiskFinder::more(const QString& key)
{
    if (!key.contains(kMore))
    {
        return false;
    }

    if (m_pages.empty() || !m_asked.empty())
    {
        return true;
    }

    const bool up = key.endsWith(u'<');
    int first = m_pages.begin()->first - (up ? 1 : 0);
    int last = m_pages.rbegin()->first + (up ? 0 : 1);

    if (last - first >= kHeld)
    {
        (up ? last : first) = up ? first + kHeld - 1 : last - kHeld + 1;
    }

    std::set<int> pages;

    for (int i = std::max(0, first); i <= last; ++i)
    {
        pages.insert(i);
    }

    ask(pages);
    return true;
}

void DiskFinder::watch(int first, int last)
{
    const QList<QVariantMap> rows = m_rows.rows();
    for (int i = std::max(0, first); i <= last && i < rows.size(); ++i)
    {
        more(rows[i].value(QStringLiteral("key")).toString());
    }
}

std::vector<std::string> DiskFinder::way(const std::string& path) const
{
    const Entry* root = nullptr;

    for (const Entry& one : m_roots)
    {
        if (Names::holds(one.name, path) && (!root || one.name.size() > root->name.size()))
        {
            root = &one;
        }
    }

    std::vector<std::string> out{ path };

    while (root && out.back().size() > root->name.size())
    {
        const std::string above = Names::folderOf(out.back());

        if (above.empty())
        {
            break;
        }

        out.push_back(above);
    }

    std::ranges::reverse(out);
    return out;
}

QVariantMap DiskFinder::row(const std::string& path, const QString& text, int depth, int sign, int glyph)
{
    return QVariantMap
    {
        { "key", QString::fromStdString(path) },
        { "text", text },
        { "depth", depth },
        { "sign", sign },
        { "glyph", glyph }
    };
}

void DiskFinder::show()
{
    QList<QVariantMap> rows;
    std::set<std::string> shown;

    const auto rest = [&rows](int left, const char* key)
    {
        if (left > 0)
        {
            rows << row(key, tr("%n more", nullptr, left), 0, DiskTree::None, int(ui_style::Glyph::More));
        }
    };

    const auto add = [&](const std::string& path)
    {
        const std::vector<std::string> all = way(path);
        for (std::size_t i = 0; i < all.size(); ++i)
        {
            if (!shown.insert(all[i]).second)
            {
                continue;
            }

            const auto isIt = [&](const Entry& root)
            {
                return root.name == all[i];
            };

            const auto root = std::ranges::find_if(m_roots, isIt);
            const bool disk = root != m_roots.end() && root->kind == Entry::Kind::Volume;
            const bool top = root != m_roots.end();

            rows << row(all[i], top ? DiskWords::root(all[i]) : DiskWords::shown(Names::last(all[i])), int(i),
                        i + 1 < all.size() ? DiskTree::Way : DiskTree::None,
                        int(disk ? ui_style::Glyph::Computer : ui_style::Glyph::Folder));
        }
    };

    if (!m_pages.empty())
    {
        rest(m_pages.begin()->first * kPage, "\n<");

        for (const auto& [number, page] : m_pages)
        {
            std::ranges::for_each(page, add);
        }

        rest(m_total - m_pages.rbegin()->first * kPage - int(m_pages.rbegin()->second.size()), "\n>");
    }

    m_rows.put(rows);
}

} // namespace updraft::fleet_ui

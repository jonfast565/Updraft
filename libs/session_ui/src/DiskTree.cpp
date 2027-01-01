#include "updraft/session_ui/DiskTree.h"

#include "updraft/files/Names.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Icons.h"

#include <algorithm>
#include <map>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;
using files::Names;

namespace
{

constexpr std::size_t kHeld = 4; // pages of one folder
constexpr int kNear = -1;        // the page with the one that is led to
constexpr QChar kMore = u'\n';   // in the key of a row for the others; no name that can be used has it

} // namespace

// One folder, with some of those in it: pages that stand one below the other, and the one on the way to what is shown.
struct DiskTree::Node
{
    std::string path;
    QString text;
    bool disk = false;
    bool open = false;
    bool known = false;
    int total = 0;
    std::set<int> asked;
    std::map<int, std::vector<std::unique_ptr<Node>>> pages;
    std::vector<std::unique_ptr<Node>> led; // that are in none of these, whatever they are

    template <class F>
    Node* find(F is) const
    {
        for (const auto& [number, page] : pages)
        {
            if (const auto it = std::ranges::find_if(page, is); it != page.end())
            {
                return it->get();
            }
        }

        const auto it = std::ranges::find_if(led, is);

        return it == led.end() ? nullptr : it->get();
    }

    Node* next(const std::string& folder) const // the one that leads there
    {
        const auto leads = [&folder](const auto& one)
        {
            return Names::holds(one->path, folder);
        };

        return find(leads);
    }

    int above() const { return pages.empty() ? 0 : pages.begin()->first * kPage; }

    int below() const
    {
        return pages.empty() ? 0 : total - pages.rbegin()->first * kPage - int(pages.rbegin()->second.size());
    }
};

DiskTree::DiskTree(Ask ask, QObject* parent)
    : QObject(parent),
      m_ask(std::move(ask)),
      m_rows({ "text", "depth", "sign", "glyph" })
{}

DiskTree::~DiskTree() = default;

void DiskTree::setRoots(const std::vector<Entry>& roots)
{
    std::vector<std::unique_ptr<Node>> now;

    for (const Entry& e : roots)
    {
        const auto isIt = [&e](const auto& node)
        {
            return node && node->path == e.name;
        };

        if (const auto old = std::ranges::find_if(m_roots, isIt); old != m_roots.end())
        {
            now.push_back(std::move(*old));
            continue;
        }

        auto node = std::make_unique<Node>();
        const std::string name = Names::last(e.name);

        node->path = e.name;
        node->disk = e.kind == Entry::Kind::Volume;
        node->text = e.name == "/" ? tr("The disk") : DiskWords::shown(name.empty() ? e.name : name);

        now.push_back(std::move(node));
    }

    m_roots = std::move(now);
    show();
}

// The one that is there already, with what is known of it.
std::unique_ptr<DiskTree::Node> DiskTree::release(Node& node, const std::string& path)
{
    const auto isIt = [&path](const auto& one)
    {
        return one->path == path;
    };

    const auto from = [&](std::vector<std::unique_ptr<Node>>& some)
    {
        const auto it = std::ranges::find_if(some, isIt);
        std::unique_ptr<Node> out;

        if (it != some.end())
        {
            out = std::move(*it);
            some.erase(it);
        }

        return out;
    };

    if (auto one = from(node.led))
    {
        return one;
    }

    for (auto& [number, page] : node.pages)
    {
        if (auto one = from(page))
        {
            return one;
        }
    }

    return nullptr;
}

// What was only shown because somebody was in it goes: it may be hidden, or gone by now.
void DiskTree::leave(Node& node) const
{
    const auto isLeft = [this](const auto& one)
    {
        return !Names::holds(one->path, m_shown);
    };

    std::erase_if(node.led, isLeft);

    for (const auto& one : node.led)
    {
        leave(*one);
    }

    for (const auto& [number, page] : node.pages)
    {
        for (const auto& one : page)
        {
            leave(*one);
        }
    }
}

// Only the way to what is shown stays without its page.
void DiskTree::drop(Node& node, int page) const
{
    auto some = node.pages.extract(page);

    if (!some)
    {
        return;
    }

    for (auto& one : some.mapped())
    {
        if (!m_shown.empty() && Names::holds(one->path, m_shown))
        {
            node.led.push_back(std::move(one));
        }
    }
}

// The far end goes: who scrolled to one end isn't at the other.
void DiskTree::trim(Node& node, int last) const
{
    while (node.pages.size() > kHeld)
    {
        const int first = node.pages.begin()->first;
        const int end = node.pages.rbegin()->first;

        drop(node, last - first > end - last ? first : end);
    }
}

bool DiskTree::take(const files::Messages::Paged& page)
{
    const auto asked = m_asked.extract(page.id);

    if (!asked)
    {
        return false;
    }

    Node* node = find(asked.mapped().first);

    if (!node)
    {
        m_way.erase(page.id);
        return true;
    }

    const int number = int(page.from) / kPage;

    node->asked.erase(asked.mapped().second);
    node->known = true;
    node->total = int(page.total);

    std::vector<std::unique_ptr<Node>> some;
    std::vector<std::string> opened;

    for (const Entry& e : page.items)
    {
        const std::string path = Names::join(node->path, e.name);
        auto one = release(*node, path);

        if (!one)
        {
            one = std::make_unique<Node>();
            one->path = path;
            one->text = DiskWords::shown(e.name);
        }

        if (!one->known && m_open.contains(path))
        {
            opened.push_back(path);
        }

        some.push_back(std::move(one));
    }

    drop(*node, number);

    if (!some.empty())
    {
        node->pages[number] = std::move(some);
    }

    // of a folder that got shorter
    while (!node->pages.empty() && node->pages.rbegin()->first * kPage >= node->total)
    {
        drop(*node, node->pages.rbegin()->first);
    }

    trim(*node, number);

    for (const std::string& path : opened)
    {
        if (Node* one = find(path); one && one->path == path)
        {
            unfold(*one);
        }
    }

    show();

    if (m_way.erase(page.id) > 0)
    {
        emit leadingChanged();
    }

    return true;
}

void DiskTree::ask(Node& node, int page)
{
    if (!node.asked.insert(page).second)
    {
        return;
    }

    files::Messages::Page q;

    q.look.folder = node.path;
    q.look.hidden = m_hidden;
    q.look.folders = true;
    q.from = std::uint32_t(std::max(0, page) * kPage);
    q.count = kPage;
    q.near = page == kNear && !node.led.empty() ? Names::last(node.led.back()->path) : std::string();

    if (const std::uint32_t id = m_ask(q))
    {
        m_asked[id] = { node.path, page };
    }
}

void DiskTree::again(const std::string& folder)
{
    Node* node = find(folder);

    if (!node || !node->known)
    {
        return;
    }

    if (node->pages.empty())
    {
        ask(*node, 0);
    }

    for (const auto& [number, page] : node->pages)
    {
        ask(*node, number);
    }
}

bool DiskTree::more(const QString& key)
{
    const qsizetype at = key.indexOf(kMore);

    if (at < 0)
    {
        return false;
    }

    Node* node = find(key.left(at).toStdString());
    if (node && !node->pages.empty())
    {
        ask(*node, key.endsWith(u'<') ? node->pages.begin()->first - 1 : node->pages.rbegin()->first + 1);
    }

    return true;
}

void DiskTree::watch(int first, int last)
{
    const QList<QVariantMap>& rows = m_rows.rows();
    QStringList keys;

    for (int i = std::max(0, first); i <= last && i < rows.size(); ++i)
    {
        keys << rows[i].value(QStringLiteral("key")).toString();
    }

    for (const QString& key : std::as_const(keys))
    {
        more(key);
    }
}

// The machine picks them, so all are asked for anew.
void DiskTree::setHidden(bool shown)
{
    if (std::exchange(m_hidden, shown) == shown)
    {
        return;
    }

    m_asked.clear();
    m_way.clear();

    for (const auto& root : m_roots)
    {
        root->pages.clear();
        root->led.clear();
        root->asked.clear();
        root->known = false;
    }

    reveal(std::string(m_shown));

    for (const auto& root : m_roots)
    {
        if (root->open)
        {
            unfold(*root);
        }
    }

    show();
}

void DiskTree::clear()
{
    m_roots.clear();
    m_asked.clear();
    m_way.clear();
    m_open.clear();
    m_shown.clear();
    show();
}

DiskTree::Node* DiskTree::rootOf(const std::string& folder) const
{
    Node* best = nullptr;

    for (const auto& root : m_roots)
    {
        if (Names::holds(root->path, folder) && (!best || root->path.size() > best->path.size()))
        {
            best = root.get();
        }
    }

    return best;
}

DiskTree::Node* DiskTree::find(const std::string& folder) const
{
    Node* node = rootOf(folder);

    while (node && node->path != folder)
    {
        node = node->next(folder);
    }

    return node;
}

void DiskTree::unfold(Node& node)
{
    node.open = true;
    m_open.insert(node.path);

    if (!node.known && node.asked.empty())
    {
        ask(node, kNear);
    }
}

// The system's own links lead on, too ("/var" on a Mac), and hidden folders: where somebody is has to be in sight.
DiskTree::Node* DiskTree::led(Node& node, const std::string& folder)
{
    Node* next = node.next(folder);

    if (!next)
    {
        const std::size_t from = node.path.ends_with('/') ? node.path.size() : node.path.size() + 1;
        auto one = std::make_unique<Node>();

        one->path = folder.substr(0, folder.find('/', from));
        one->text = DiskWords::shown(Names::last(one->path));

        next = node.led.emplace_back(std::move(one)).get();
    }

    return next;
}

// At once: what else is in the folders above follows, and may take long where there is much.
void DiskTree::reveal(const std::string& folder)
{
    Node* node = rootOf(folder);
    const auto before = m_asked;

    m_shown = folder;

    for (const auto& root : m_roots)
    {
        leave(*root);
    }

    while (node && node->path != folder)
    {
        Node* next = led(*node, folder);

        unfold(*node);
        node = next;
    }

    for (const auto& [id, what] : m_asked)
    {
        if (!before.contains(id))
        {
            m_way.insert(id);
        }
    }

    show();
    emit leadingChanged();
}

void DiskTree::open(const QString& key, bool on)
{
    Node* node = find(key.toStdString());

    if (!node)
    {
        return;
    }

    if (on)
    {
        unfold(*node);
    }
    else
    {
        node->open = false;
        m_open.erase(node->path);
    }

    show();
}

void DiskTree::toggle(const QString& key)
{
    if (const Node* node = find(key.toStdString()))
    {
        open(key, !node->open);
    }
}

QString DiskTree::back(const QString& key)
{
    if (const Node* node = find(key.toStdString());
        node && node->open && (!node->known || node->total > 0 || !node->led.empty()))
    {
        open(key, false);
        return {};
    }

    const std::string path = key.toStdString();
    const Node* root = rootOf(path);

    return !root || root->path == path ? QString() : QString::fromStdString(Names::folderOf(path));
}

void DiskTree::add(const Node& node, int depth, QList<QVariantMap>* out) const
{
    const bool any = !node.known || node.total > 0 || !node.led.empty();
    *out << QVariantMap
    {
        {
            "key",
            QString::fromStdString(node.path)
        },
        {
            "text",
            node.text
        },
        {
            "depth",
            depth
        },
        {
            "sign",
            int(!any        ? None
                : node.open ? Minus
                            : Plus)
        },
        {
            "glyph",
            int(node.disk ? ui_style::Glyph::Computer : ui_style::Glyph::Folder)
        }
    };

    if (!node.open)
    {
        return;
    }

    // those without a page stand where they belong, before or after the others
    std::vector<const Node*> led;

    for (const auto& one : node.led)
    {
        led.push_back(one.get());
    }

    const auto folded = [](const Node* one)
    {
        return Names::folded(one->path);
    };

    std::ranges::sort(led, Names::before, folded);

    auto next = led.begin();

    const auto addBefore = [&](const std::string& name)
    {
        for (; next != led.end() && Names::before(folded(*next), name); ++next)
        {
            add(**next, depth + 1, out);
        }
    };

    if (!node.pages.empty() && !node.pages.begin()->second.empty())
    {
        addBefore(folded(node.pages.begin()->second.front().get()));
        addRest(node, depth + 1, true, out);
    }

    for (const auto& [number, page] : node.pages)
    {
        for (const auto& one : page)
        {
            addBefore(folded(one.get()));
            add(*one, depth + 1, out);
        }
    }

    addRest(node, depth + 1, false, out);

    for (; next != led.end(); ++next)
    {
        add(**next, depth + 1, out);
    }
}

void DiskTree::addRest(const Node& node, int depth, bool above, QList<QVariantMap>* out)
{
    const int left = above ? node.above() : node.below();

    if (left <= 0)
    {
        return;
    }

    *out << QVariantMap
    {
        {
            "key",
            QString::fromStdString(node.path) + kMore + (above ? u'<' : u'>')
        },
        {
            "text",
            tr("%n more", nullptr, left)
        },
        {
            "depth",
            depth
        },
        {
            "sign",
            int(None)
        },
        {
            "glyph",
            int(ui_style::Glyph::More)
        }
    };
}

void DiskTree::show()
{
    QList<QVariantMap> rows;

    for (const auto& root : m_roots)
    {
        add(*root, 0, &rows);
    }

    m_rows.put(rows);
}

} // namespace updraft::fleet_ui

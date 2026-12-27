#include "updraft/results/TextStore.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <vector>

namespace updraft::results
{

using base::Fs;

TextStore::Writer::Writer(TextStore& store)
    : m_store(store)
{
    const std::lock_guard<std::mutex> lock(store.m_mutex);
    m_file = store.path("part-" + std::to_string(++store.m_next));
}

TextStore::Writer::~Writer()
{
    m_out.close();

    if (!m_file.empty())
    {
        Fs::remove(m_file);
    }
}

void TextStore::Writer::add(std::string_view data)
{
    if (data.empty())
    {
        return;
    }

    if (m_size == 0)
    {
        m_out.open(Fs::path(m_file), std::ios::binary | std::ios::trunc); // the folder is the owner's alone
    }

    m_out.write(data.data(), std::streamsize(data.size()));
    m_hash.add(data);
    m_size += std::int64_t(data.size());
}

bool TextStore::Writer::finish(std::string* key)
{
    key->clear();

    if (m_size == 0)
    {
        return true;
    }

    m_out.close();

    if (!m_out)
    {
        return false;
    }

    const std::string name = base::Crypto::toHex(m_hash.finish());
    const std::lock_guard<std::mutex> lock(m_store.m_mutex);

    if (!m_store.m_sizes.count(name))
    {
        std::error_code ec;
        std::filesystem::rename(Fs::path(m_file), Fs::path(m_store.path(name)), ec);

        if (ec)
        {
            return false;
        }

        m_store.m_sizes[name] = m_size;
    }

    *key = name;
    return true;
}

std::int64_t TextStore::size(const std::string& key) const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_sizes.find(key);
    return it == m_sizes.end() ? 0 : it->second;
}

int TextStore::count() const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    return int(m_sizes.size());
}

bool TextStore::read(const std::string& key, const std::function<bool(std::string_view)>& piece) const
{
    if (key.empty())
    {
        return true;
    }

    if (size(key) == 0)
    {
        return false; // not one of ours: never a path
    }

    std::ifstream in(Fs::path(path(key)), std::ios::binary);

    std::vector<char> buffer(kPiece);
    while (in.read(buffer.data(), std::streamsize(buffer.size())) || in.gcount() > 0)
    {
        if (!piece(std::string_view(buffer.data(), std::size_t(in.gcount()))))
        {
            return true;
        }
    }

    return in.eof();
}

std::string TextStore::text(const std::string& key, std::size_t max, bool* cut) const
{
    std::string out;
    read(key,
         [&](std::string_view p)
         {
             out.append(p);
             return out.size() <= max;
         });
    const bool more = out.size() > max;

    if (cut)
    {
        *cut = more;
    }

    if (!more)
    {
        return out;
    }

    while (max > 0 && (static_cast<unsigned char>(out[max]) & 0xC0) == 0x80)
    {
        --max;
    }

    out.resize(max);
    return out;
}

bool TextStore::contains(const std::string& key, std::string_view needle) const
{
    if (needle.empty())
    {
        return true;
    }

    const std::string want = base::Text::lower(needle);
    std::string tail;
    bool found = false;
    read(key,
         [&](std::string_view p)
         {
             tail += base::Text::lower(p);
             found = tail.find(want) != std::string::npos;

             if (tail.size() >= want.size())
             {
                 tail.erase(0, tail.size() - (want.size() - 1)); // a match may straddle two pieces
             }

             return !found;
         });
    return found;
}

namespace
{

// Past an escape sequence that starts at `i` (an ESC, or the one-character form of CSI, OSC ... that `c1` names).
std::size_t pastEscape(std::string_view s, std::size_t i, char kind)
{
    const auto at = [&](std::size_t k)
    {
        return k < s.size() ? static_cast<unsigned char>(s[k]) : 0;
    };

    if (kind == '[')
    { // CSI: parameters, then a final byte from @ to ~
        while (i < s.size() && at(i) >= 0x20 && at(i) < 0x40)
        {
            ++i;
        }

        return at(i) >= 0x40 && at(i) < 0x7F ? i + 1 : i;
    }

    if (kind == ']' || kind == 'P' || kind == 'X' || kind == '^' || kind == '_')
    { // a string, to BEL, ESC \ or the end of the line
        while (i < s.size() && s[i] != '\n')
        {
            if (s[i] == '\a')
            {
                return i + 1;
            }

            if (s[i] == '\x1B')
            {
                return at(i + 1) == '\\' ? i + 2 : i;
            }

            if (at(i) == 0xC2 && at(i + 1) == 0x9C)
            {
                return i + 2;
            }

            ++i;
        }

        return i;
    }

    if (std::string_view(" #%()*+-./").find(kind) != std::string_view::npos)
    {
        return at(i) >= 0x30 && at(i) < 0x7F ? i + 1 : i; // a character set
    }

    return i;
}

} // namespace

std::string PlainText::clean(std::string_view s)
{
    std::string out;
    out.reserve(s.size());

    for (std::size_t i = 0; i < s.size();)
    {
        const auto c = static_cast<unsigned char>(s[i]);
        const unsigned char n = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;

        if (c == 0x1B)
        {
            i = n ? pastEscape(s, i + 2, char(n)) : i + 1;
            continue;
        }

        if (c == 0xC2 && n >= 0x80 && n < 0xA0)
        {
            i = pastEscape(s, i + 2, char(n - 0x40));
            continue;
        } // C1 controls

        if (c == '\r')
        {
            out += '\n';
            i += n == '\n' ? 2 : 1;
            continue;
        }

        // marks that reorder text on screen
        if (c == 0xE2 && i + 2 < s.size() &&
            ((n == 0x80 && static_cast<unsigned char>(s[i + 2]) >= 0xAA &&
              static_cast<unsigned char>(s[i + 2]) <= 0xAE) ||
             (n == 0x81 && static_cast<unsigned char>(s[i + 2]) >= 0xA6 &&
              static_cast<unsigned char>(s[i + 2]) <= 0xA9)))
        {
            i += 3;
            continue;
        }

        if ((c >= 0x20 && c != 0x7F) || c == '\n' || c == '\t')
        {
            out += s[i];
        }

        ++i;
    }

    return out;
}

} // namespace updraft::results

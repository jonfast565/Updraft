#include "updraft/results/TextStore.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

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

    const auto piece = [&](std::string_view p)
    {
        out.append(p);
        return out.size() <= max;
    };

    read(key, piece);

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

    const auto piece = [&](std::string_view p)
    {
        tail += base::Text::lower(p);
        found = tail.find(want) != std::string::npos;

        if (tail.size() >= want.size())
        {
            tail.erase(0, tail.size() - (want.size() - 1)); // a match may straddle two pieces
        }

        return !found;
    };

    read(key, piece);
    return found;
}

} // namespace updraft::results

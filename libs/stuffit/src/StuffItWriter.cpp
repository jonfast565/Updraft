#include "updraft/stuffit/StuffItWriter.h"

#include "stuffit/ForkWriter.h"

#include "updraft/base/Text.h"
#include "updraft/stuffit/Charset.h"

#include <set>

namespace updraft::legacy
{

namespace
{

constexpr std::uint64_t kStart = 22;
constexpr std::uint64_t kHeader = 112;
constexpr std::uint64_t kLargest = 0x7fffffff; // an old Mac counts with a sign
constexpr unsigned kStored = 0;
constexpr unsigned kFolder = 32;
constexpr unsigned kFolderEnd = 33;
constexpr std::size_t kNameField = 63;
constexpr int kDeepest = 50;
constexpr const char* kStopped = "cancelled";

}

std::string StuffItWriter::big(std::uint32_t value, int bytes)
{
    std::string text;

    for (int i = bytes - 1; i >= 0; --i)
    {
        text += char(value >> (8 * i) & 0xff);
    }

    return text;
}

std::string StuffItWriter::write(const std::vector<Item>& items)
{
    const std::uint64_t size = kStart + sizeOf(items);

    if (size > kLargest)
    {
        return "it is larger than 2 GB, more than an old Mac can open";
    }

    std::string why = put("SIT!" + big(std::uint32_t(items.size()), 2) + big(std::uint32_t(size), 4) + "rLau\1" +
                          std::string(7, '\0'));

    return why.empty() ? writeAll(items, 0) : why;
}

std::uint64_t StuffItWriter::sizeOf(const std::vector<Item>& items)
{
    std::uint64_t size = 0;

    for (const Item& item : items)
    {
        size +=
            kHeader + (item.folder ? kHeader + sizeOf(item.items) : std::uint64_t(item.resource.size) + item.data.size);
    }

    return size;
}

std::string StuffItWriter::checkName(const std::string& name, std::string* old)
{
    const std::string whole = base::Text::nfc(name); // a Mac takes the letters of its own disk apart

    *old = Charset::fromUtf8(whole, Charset::Name::MacRoman);

    if (old->empty() || old->size() > kLongestName)
    {
        return "an old Mac takes names of up to 31 characters: " + name;
    }

    if (Charset::toUtf8(*old, Charset::Name::MacRoman) != whole || whole.find(':') != std::string::npos)
    {
        return "a name has characters an old Mac doesn't know: " + name;
    }

    return {};
}

std::string StuffItWriter::writeAll(const std::vector<Item>& items, int depth)
{
    std::set<std::string> names;

    if (depth > kDeepest)
    {
        return "its folders are nested too deeply";
    }

    for (const Item& item : items)
    {
        std::string name;
        std::string why = checkName(item.name, &name);

        if (why.empty() && !names.insert(base::Text::lower(base::Text::nfc(item.name))).second)
        {
            why = "an old Mac takes two names for the same: " + item.name;
        }

        if (why.empty())
        {
            why = item.folder ? put(header(kFolder, name, item, 0, 0)) : writeFile(item, name);
        }

        if (why.empty() && item.folder)
        {
            why = writeAll(item.items, depth + 1);
        }

        if (why.empty() && item.folder)
        {
            why = put(header(kFolderEnd, {}, {}, 0, 0));
        }

        if (!why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string StuffItWriter::writeFile(const Item& item, const std::string& name)
{
    std::uint16_t resource = 0;
    std::uint16_t data = 0;
    std::string why = sum(item.resource, &resource);

    if (why.empty())
    {
        why = sum(item.data, &data);
    }

    if (why.empty())
    {
        why = put(header(kStored, name, item, resource, data));
    }

    if (why.empty())
    {
        why = copy(item.resource);
    }

    return why.empty() ? copy(item.data) : why;
}

std::string StuffItWriter::sum(const Fork& fork, std::uint16_t* crc)
{
    const auto add = [crc](std::string_view part)
    {
        *crc = stuffit::ForkWriter::crc16(*crc, part.data(), part.size());

        return true;
    };

    return fork.size == 0 ? std::string() : fork.read(add);
}

std::string StuffItWriter::copy(const Fork& fork)
{
    std::uint64_t done = 0;

    const auto pass = [&](std::string_view part)
    {
        done += part.size();
        return done <= fork.size && m_to(part);
    };

    if (fork.size == 0)
    {
        return {};
    }

    const std::string why = fork.read(pass);
    const bool changed = done > fork.size || (why.empty() && done != fork.size);

    return changed ? "a file changed while it was read" : why;
}

std::string StuffItWriter::put(std::string_view bytes)
{
    return m_to(bytes) ? std::string() : kStopped;
}

std::string StuffItWriter::header(unsigned kind, const std::string& name, const Item& item, std::uint16_t resource,
                                  std::uint16_t data)
{
    std::string text{ char(kind), char(kind), char(name.size()) };

    text += name + std::string(kNameField - name.size(), '\0');
    text += big(item.type, 4) + big(item.creator, 4) + big(item.finderFlags, 2);
    text += big(item.modified, 4) + big(item.modified, 4);

    for (int i = 0; i < 2; ++i) // unpacked and packed, which is the same here
    {
        text += big(item.resource.size, 4) + big(item.data.size, 4);
    }

    text += big(resource, 2) + big(data, 2) + std::string(6, '\0');
    return text + big(stuffit::ForkWriter::crc16(0, text.data(), text.size()), 2);
}

} // namespace updraft::legacy

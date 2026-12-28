#include "PackageFile.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Progress.h"
#include "updraft/legacy/SetupWork.h"
#include "updraft/package/GzipDecompressor.h"
#include "updraft/package/Package.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarReader.h"

#include <cstdio>
#include <memory>

namespace updraft::legacy
{

using base::Json;
using base::Text;

class PackageFile::Reader
{
public:
    Reader(PackageFile& out, Ground& ground, std::string folder)
        : m_out(out),
          m_ground(ground),
          m_folder(std::move(folder))
    {}

    std::string run(Stream& in)
    {
        pkg::GzipDecompressor gz;

        const auto onEntry = [this](const pkg::TarEntry& e)
        {
            return entry(e);
        };

        const auto onData = [this](const char* d, std::int64_t n)
        {
            return data(d, n);
        };

        const auto onEntryEnd = [this]
        {
            return end();
        };

        pkg::TarReader tar({ onEntry, onData, onEntryEnd });
        std::vector<char> block(32 * 1024);
        std::ptrdiff_t n = 0;

        for (bool first = true; (n = in.read(block.data(), block.size())) > 0; first = false)
        {
            const std::string_view bytes(block.data(), std::size_t(n));

            if (first && !pkg::GzipDecompressor::is(bytes))
            {
                return "This package is not compressed with gzip, the only kind this client opens";
            }

            const auto sink = [&](std::string_view part)
            {
                const auto feed = tar.feed(part.data(), std::int64_t(part.size()));

                return feed ? fail(feed->message) : m_why.empty();
            };

            const auto broken = gz.feed(bytes, sink);

            if (!m_why.empty())
            {
                return m_why;
            }

            if (broken)
            {
                return broken->message;
            }
        }

        if (n < 0 || !gz.finished())
        {
            return "The package is not whole";
        }

        if (const auto result = tar.finish())
        {
            return result->message;
        }

        return program();
    }

private:
    static constexpr std::int64_t kMaxScript = 4 * 1024 * 1024;
    static constexpr int kMaxEntries = 50000;

    bool fail(std::string why)
    {
        if (m_why.empty())
        {
            m_why = std::move(why);
        }

        return false;
    }

    bool entry(const pkg::TarEntry& e)
    {
        if (++m_count > kMaxEntries)
        {
            return fail("The package has too many files");
        }

        if (const std::string why = pkg::Package::validateEntryPath(e.path); !why.empty())
        {
            return fail("Unsafe path in the package: " + why);
        }

        if ((m_count == 1) != (e.path == "package.json"))
        {
            return fail("package.json must come first");
        }

        m_text = e.path == "package.json"     ? &m_info
                 : e.path == "install.udsc"   ? &m_script
                 : e.path == "uninstall.udsc" ? &m_out.removal
                                              : nullptr;

        if (m_text)
        {
            return e.size <= kMaxScript || fail(e.path + " is too large");
        }

        if (e.path == "payload")
        {
            return true;
        }

        if (e.path.rfind("payload/", 0) != 0)
        {
            return fail("Unexpected file in the package: " + e.path);
        }

        return payload(e.path.substr(8), e);
    }

    bool payload(const std::string& path, const pkg::TarEntry& e)
    {
        Item item
        {
            {},
            e.size,
            e.mode
        };

        if (e.type != '5')
        {
            char name[16];

            std::snprintf(name, sizeof name, "p%06d", m_count);
            item.file = m_folder + "/" + name;
            m_file = m_ground.host.open(m_ground.native(item.file), true);

            if (!m_file)
            {
                return fail("Cannot write " + item.file);
            }

            m_name = path;
            m_size = e.size;
            m_got = 0;
        }

        return m_out.items.emplace(path, item).second || fail("Twice in the package: " + path);
    }

    // Which file it is at, for the window of an installer.
    void tell() const
    {
        if (SetupWork* work = m_ground.host.setupWork(); work && m_size > 0)
        {
            work->file(m_name, int(100 * m_got / m_size));
        }
    }

    bool data(const char* d, std::int64_t n)
    {
        if (m_file)
        {
            m_got += n;
            tell();
        }

        if (m_text)
        {
            m_text->append(d, std::size_t(n));
        }

        return !m_file || m_file->write(d, std::size_t(n)) ||
               fail("Cannot write the package's files (is the disk full?)");
    }

    bool end()
    {
        const bool whole = !m_file || m_file->finish();

        m_file.reset();
        m_text = nullptr;
        return whole || fail("Cannot write the package's files (is the disk full?)");
    }

    std::string program()
    {
        const auto info = Json::parse(m_info);

        if (!info || (*info)["format_version"].integer() != 1)
        {
            return "The package was made for a newer Updraft";
        }

        m_out.product = (*info)["product"].asString();
        m_out.version = (*info)["version"].asString();
        m_out.platform = (*info)["platform"].asString();

        std::string why;

        m_out.program = uds::Program::parse(m_script, &why);

        if (m_out.removal.empty())
        {
            m_out.removal = m_script; // it holds the un.* functions, too
        }

        return m_out.program ? std::string() : "The package's script: " + why;
    }

    PackageFile& m_out;
    Ground& m_ground;
    std::string m_folder;
    std::string m_why;
    std::string m_info;
    std::string m_script;
    std::string* m_text = nullptr;
    std::unique_ptr<Stream> m_file;
    std::string m_name; // of the file that is being written, its size and how much of it is there
    std::int64_t m_size = 0;
    std::int64_t m_got = 0;
    int m_count = 0;
};

std::int64_t PackageFile::bytes() const
{
    std::int64_t all = 0;

    for (const auto& [path, item] : items)
    {
        all += item.size;
    }

    return all;
}

std::string PackageFile::unpack(Ground& ground, const std::string& file, const std::string& folder, std::int64_t size)
{
    const auto in = Progress::counted(ground.host, ground.host.open(file, false), size, 0, kUnpacked);

    if (!in)
    {
        return "Cannot open " + file;
    }

    if (!ground.makeFolder(folder))
    {
        return "Cannot create " + folder;
    }

    return Reader(*this, ground, folder).run(*in);
}

} // namespace updraft::legacy

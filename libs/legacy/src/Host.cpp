#include "updraft/legacy/Host.h"

#include "updraft/stuffit/Stream.h"

namespace updraft::legacy
{

class Host::CStream : public Stream
{
public:
    CStream(Host& host, std::FILE* file, bool writing)
        : m_host(host),
          m_file(file),
          m_writing(writing)
    {}

    ~CStream() override
    {
        if (m_file)
        {
            std::fclose(m_file);
        }
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        const std::size_t n = std::fread(to, 1, max, m_file);

        return n == 0 && std::ferror(m_file) ? -1 : std::ptrdiff_t(n);
    }

    bool write(const char* from, std::size_t count) override { return std::fwrite(from, 1, count, m_file) == count; }

    bool finish() override
    {
        const bool kept = !m_writing || (std::fflush(m_file) == 0 && m_host.commit(m_file));
        std::FILE* file = m_file;

        m_file = nullptr;
        return std::fclose(file) == 0 && kept;
    }

private:
    Host& m_host;
    std::FILE* m_file;
    bool m_writing;
};

std::unique_ptr<Stream> Host::open(const std::string& path, bool write)
{
    std::FILE* file = std::fopen(path.c_str(), write ? "wb" : "rb");

    return file ? std::make_unique<CStream>(*this, file, write) : nullptr;
}

std::unique_ptr<Stream> Host::streamOf(std::FILE* file)
{
    return file ? std::make_unique<CStream>(*this, file, false) : nullptr;
}

std::unique_ptr<Stream> Host::connect(const std::string&, int, std::string* why)
{
    *why = "this client has no network";

    return nullptr;
}

std::unique_ptr<Stream> Host::fetch(const Address&, const std::optional<Proxy>&, Answer*, std::string* why)
{
    *why = "this client cannot fetch that";

    return nullptr;
}

std::unique_ptr<Stream> Host::secured(std::unique_ptr<Stream>, const std::string&, std::string* why)
{
    *why = "this client has no https";

    return nullptr;
}

std::optional<Proxy> Host::proxyFor(const std::string& server) const
{
    if (ProxySettings::loopback(server))
    {
        return std::nullopt;
    }

    if (m_proxy && m_proxy->none())
    {
        return std::nullopt;
    }

    return m_proxy ? m_proxy : proxies().forServer(server);
}

} // namespace updraft::legacy

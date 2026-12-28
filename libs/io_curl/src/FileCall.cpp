#include "FileCall.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Url.h"

#include <filesystem>

namespace updraft::io
{

namespace
{

constexpr std::size_t kChunk = 64 * 1024;

}

std::string FileCall::pathOf(const std::string& url)
{
    std::string rest = url.substr(std::string_view("file://").size());

    if (rest.rfind("localhost/", 0) == 0)
    {
        rest.erase(0, std::string_view("localhost").size());
    }

    std::string path = base::Url::percentDecode(rest);

#ifdef _WIN32
    if (path.size() > 2 && path[0] == '/' && path[2] == ':')
    {
        path.erase(0, 1); // /C:/x -> C:/x
    }
#endif

    return path;
}

std::shared_ptr<FileCall> FileCall::start(Scheduler& loop, HttpRequest request, HttpClient::Handlers h)
{
    std::shared_ptr<FileCall> call(new FileCall(loop, std::move(request), std::move(h)));

    auto path = [call]
    {
        call->begin();
    };

    loop.post(std::move(path)); // handlers never run inside send()
    return call;
}

void FileCall::begin()
{
    if (m_done)
    {
        return;
    }

    const std::filesystem::path path = base::Fs::path(pathOf(m_req.url));
    std::error_code ec;
    HttpResponse response;
    response.url = m_req.url;
    response.status = std::filesystem::is_regular_file(path, ec) ? 200 : 404;

    if (response.status == 200)
    {
        m_in.open(path, std::ios::binary);

        if (!m_in)
        {
            response.status = 403;
        }
    }

    if (response.status == 200)
    {
        response.headers.push_back({ "Content-Length", std::to_string(std::filesystem::file_size(path, ec)) });
    }

    if (m_h.onResponse && !m_h.onResponse(response))
    {
        const base::Error error(base::Error::Kind::Cancelled, "cancelled");

        return finish(&error);
    }

    if (response.status != 200)
    {
        return finish(nullptr);
    }

    pump();
}

// One chunk per loop turn; in pull mode only while the caller keeps the buffer under its cap.
void FileCall::pump()
{
    m_pumping = false;

    if (m_done)
    {
        return;
    }

    const bool pull = !m_h.onData;

    if (pull && m_req.readBufferBytes > 0 && m_buf.size() >= m_req.readBufferBytes)
    {
        return; // read() resumes it
    }

    std::string chunk(kChunk, '\0');

    m_in.read(chunk.data(), std::streamsize(kChunk));
    chunk.resize(std::size_t(m_in.gcount()));
    m_eof = m_in.eof() || chunk.empty();

    if (!chunk.empty() && !pull && !m_h.onData(chunk))
    {
        const base::Error error(base::Error::Kind::Cancelled, "cancelled");

        return finish(&error);
    }

    if (pull)
    {
        m_buf += chunk;

        if (!chunk.empty() && m_h.onReadable)
        {
            m_h.onReadable();
        }
    }

    if (m_done)
    {
        return;
    }

    if (m_eof)
    {
        return finish(nullptr);
    }

    m_pumping = true;

    auto path = [self = shared_from_this()]
    {
        self->pump();
    };

    m_loop.post(std::move(path));
}

std::string FileCall::read(std::size_t maxBytes)
{
    std::string out = m_buf.substr(0, maxBytes);

    m_buf.erase(0, out.size());

    if (!m_done && !m_eof && !m_pumping)
    {
        m_pumping = true;

        auto path = [self = shared_from_this()]
        {
            self->pump();
        };

        m_loop.post(std::move(path));
    }

    return out;
}

void FileCall::finish(const base::Error* e)
{
    if (m_done)
    {
        return;
    }

    m_done = true;

    if (m_h.onDone)
    {
        m_h.onDone(e);
    }
}

} // namespace updraft::io

#include "UpdateFolder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/base/Text.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/Trust.h"

#include <algorithm>
#include <filesystem>

using updraft::base::Fs;
using updraft::base::Text;
using updraft::gopher::GopherServer;
using updraft::http::HttpServer;

std::string UpdateFolder::Options::problem(const Options& o)
{
    if (o.folder.empty() && (o.httpPort >= 0 || o.gopherPort >= 0))
    {
        return "updates-port and gopher-port need updates, the folder to hand out";
    }

    return {};
}

bool UpdateFolder::start(const Options& o, const HttpServer::Options& http, std::string* err)
{
    if (const std::string why = Options::problem(o); !why.empty())
    {
        *err = why;
        return false;
    }

    m_bind = o.bind.empty() ? http.bindAddress : o.bind;

    if (o.folder.empty())
    {
        return true;
    }

    std::error_code ec;
    const auto root = std::filesystem::canonical(Fs::path(o.folder), ec);

    if (ec || !std::filesystem::is_directory(root, ec))
    {
        *err = "there is no update folder " + o.folder;
        return false;
    }

    m_root = Fs::utf8(root);

    if (o.httpPort >= 0)
    {
        HttpServer::Options plain;
        plain.bindAddress = m_bind;
        plain.port = std::uint16_t(o.httpPort);
        plain.maxRequest = 16 * 1024;
        m_http = std::make_unique<HttpServer>(plain,
                                              [this](const auto& s, const auto& r)
                                              {
                                                  if (!serve(s, r))
                                                  {
                                                      s->send(404, "not found\n");
                                                  }
                                              });

        if (!m_http->start(err))
        {
            return false;
        }
    }

    if (o.gopherPort < 0)
    {
        return true;
    }

    GopherServer::Options g;
    g.bindAddress = m_bind;
    g.port = std::uint16_t(o.gopherPort);
    m_gopher = std::make_unique<GopherServer>(g,
                                              [this](const std::string& selector)
                                              {
                                                  return find(selector);
                                              });
    return m_gopher->start(err);
}

bool UpdateFolder::serve(const updraft::http::ResponderPtr& s, const updraft::http::Request& r) const
{
    if (!on() || r.path.rfind(kPlace, 0) != 0)
    {
        return false;
    }

    const bool read = r.method == "GET" || r.method == "HEAD";
    const auto file = read ? find(r.path) : std::nullopt;
    if (!read)
    {
        s->send(405, "only GET\n", { { "Allow", "GET, HEAD" } });
    }
    else if (!file)
    {
        s->send(404, "not found\n");
    }
    else
    {
        s->sendFile(*file, r,
                    {
                        { "Content-Type", "application/octet-stream" },
                        { "X-Content-Type-Options", "nosniff" },
                        { "Cache-Control", "no-cache" }
                    });
    }

    return true;
}

bool UpdateFolder::plainName(std::string_view name)
{
    const bool safe = std::none_of(name.begin(), name.end(),
                                   [](unsigned char c)
                                   {
                                       return c < 0x20 || c == 0x7f || c == '\\' || c == ':' || c == '/';
                                   });
    return safe && !name.empty() && name.front() != '.' && name.back() != '.' &&
           name.back() != ' '; // Windows would leave out the last
}

bool UpdateFolder::isAsset(std::string_view name)
{
    const std::string low = Text::lower(std::string(name));
    return plainName(name) && !low.ends_with(".key") && !low.ends_with(".pem") && !low.ends_with(".tmp");
}

bool UpdateFolder::isUpdate(const std::vector<std::string>& parts)
{
    if (!isAsset(parts.back()))
    {
        return false;
    }

    if (parts[0] == "releases")
    {
        return parts.size() == 4;
    }

    if (parts[0] == updraft::SoftwareIcon::kFolder)
    {
        return parts.size() == 2 && updraft::SoftwareIcon::isPlace(parts[1]);
    }

    const std::string low = Text::lower(parts.back());
    return low.ends_with(".json") || low.ends_with(".json.sig");
}

std::optional<std::string> UpdateFolder::find(std::string_view place) const
{
    if (!on() || place.substr(0, kPlace.size()) != kPlace || place.size() > 1024)
    {
        return std::nullopt;
    }

    const std::vector<std::string> parts = Text::split(place.substr(kPlace.size()), '/');
    if (!std::all_of(parts.begin(), parts.end(),
                     [](const std::string& p)
                     {
                         return plainName(p);
                     }) ||
        !isUpdate(parts))
    {
        return std::nullopt;
    }

    std::error_code ec;
    const auto root = Fs::path(m_root),
               file = std::filesystem::canonical(root / Fs::path(std::string(place.substr(kPlace.size()))), ec);

    if (ec || !std::filesystem::is_regular_file(file, ec))
    {
        return std::nullopt;
    }

    if (std::mismatch(root.begin(), root.end(), file.begin(), file.end()).first != root.end())
    {
        return std::nullopt; // a link that leads out of it
    }

    return Fs::utf8(file);
}

std::optional<UpdateFolder::TrustFiles> UpdateFolder::trustFiles() const
{
    const auto read = [this](const std::string& name, std::int64_t most)
    {
        const auto file = find(std::string(kPlace) + name);
        return file ? Fs::readFile(*file, most) : std::nullopt;
    };

    const auto json = read(updraft::TrustFile::kName, updraft::TrustFile::kMaxBytes),
               sig = read(updraft::TrustFile::kName + std::string(".sig"), updraft::Signatures::kMaxBytes);
    const std::string roots = read(updraft::RootChain::kName, updraft::RootChain::kMaxBytes).value_or(std::string());

    if (!json || !sig)
    {
        return std::nullopt;
    }

    return TrustFiles
    {
        *json,
        *sig,
        roots
    };
}

std::string UpdateFolder::trustMark() const
{
    const auto t = trustFiles();
    return t ? updraft::Trust::seenAs(t->json, t->sig, t->roots) : std::string();
}

updraft::base::Json UpdateFolder::trustAfter(std::string_view seen) const
{
    const auto t = trustFiles();

    if (!t || updraft::Trust::seenAs(t->json, t->sig, t->roots) == seen)
    {
        return {};
    }

    updraft::base::Json out = updraft::base::Json().set("file", t->json).set("signature", t->sig);
    return t->roots.empty() ? out : out.set("roots", t->roots);
}

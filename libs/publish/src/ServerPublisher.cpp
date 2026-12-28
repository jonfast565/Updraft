#include "updraft/publish/ServerPublisher.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Url.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/publish/ReleaseJoin.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <thread>

namespace updraft::publish
{

using base::Fs;
using base::Json;
using Kind = base::Error::Kind;

namespace
{

constexpr int kTimeoutMs = 120000;
constexpr int kTries = 4;
constexpr int kRounds = 4;
constexpr const char* kCancelled = "cancelled";
constexpr const char* kJson = "application/json";

}

ServerPublisher::ServerPublisher(Place to, Host host)
    : m_to(std::move(to)),
      m_host(std::move(host))
{
    while (m_to.server.ends_with('/'))
    {
        m_to.server.pop_back();
    }
}

std::string ServerPublisher::problem(const Place& to)
{
    const auto url = base::Url::parse(to.server);
    const bool here = url && url->scheme() == "http" && (url->host() == "127.0.0.1" || url->host() == "localhost");
    if (!url || url->host().empty() || !url->userInfo().empty() || !(url->scheme() == "https" || here))
    {
        return "The server address must be an https URL.";
    }

    return to.token.empty() ? "Sign in to the fleet server first." : std::string();
}

ServerPublisher::Reply ServerPublisher::send(const std::string& method, const std::string& path,
                                             const std::string& type, std::string body) const
{
    io::HttpRequest req;
    req.method = method;
    req.url = m_to.server + path;
    req.timeoutMs = kTimeoutMs;
    req.body = std::move(body);

    if (path.starts_with("/admin/"))
    {
        req.setHeader("Authorization", "Bearer " + m_to.token);
    }

    if (!type.empty())
    {
        req.setHeader("Content-Type", type);
    }

    io::EventLoop loop;
    io::CurlHttpClient client(loop);
    Reply out;
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [&out](const io::HttpResponse& r)
    {
        out.status = r.status;
        return true;
    };

    handlers.onData = [&out](std::string_view chunk)
    {
        out.body.append(chunk);
        return out.body.size() <= (8u << 20);
    };

    handlers.onDone = [&](const base::Error* e)
    {
        if (e)
        {
            out.status = 0;
            out.error = e->message;
        }

        loop.stop();
    };

    const auto call = client.send(std::move(req), std::move(handlers));

    loop.run();
    out.json = Json::parse(out.body).value_or(Json());
    return out;
}

ServerPublisher::Reply ServerPublisher::sure(const std::string& method, const std::string& path,
                                             const std::string& type, const std::string& body) const
{
    for (int i = 1;; ++i)
    {
        Reply reply = send(method, path, type, body);
        if (reply.status != 0 || i == kTries || (m_host.cancelled && m_host.cancelled()))
        {
            return reply;
        }

        std::this_thread::sleep_for(std::chrono::seconds(i));
    }
}

base::Error ServerPublisher::failed(const Reply& r, const std::string& what)
{
    if (r.status == 0)
    {
        return
        {
            Kind::Network,
            what + ": the fleet server does not answer (" + r.error + "). The next try goes on from here."
        };
    }

    const std::string& said = r.json["message"].asString();

    if (r.status == 401)
    {
        return { Kind::Http, what + ": sign in again.", r.status };
    }

    return
    {
        Kind::Http, said.empty() ? what + ": the fleet server answered " + std::to_string(r.status) + "." : said,
        r.status
    };
}

base::Result<BuiltManifest> ServerPublisher::joined(BuiltManifest built, const std::string& tag,
                                                    std::string_view secretKey) const
{
    const std::string at = StaticLayout::assetUrl("https://x/updates", built.product, tag, "manifest.json");

    if (at.empty())
    {
        return base::Error
        {
            Kind::Parse,
            "the product or tag can't be a folder's name"
        };
    }

    const std::string path = at.substr(std::string("https://x").size());
    const Reply json = sure("GET", path, {}, {});

    if (json.status == 404)
    {
        return built;
    }

    const Reply signature = json.status == 200 ? sure("GET", path + ".sig", {}, {}) : json;

    if (signature.status != 200)
    {
        return failed(signature, "Looking for an earlier release");
    }

    return ReleaseJoin::add(json.body, signature.body, std::move(built), secretKey);
}

// From where the server has it, part after part. An empty part lets it go on checking what came before it was started
// again.
std::string ServerPublisher::put(const std::string& id, std::size_t number, const Json& file, const std::string& path,
                                 std::int64_t part, std::int64_t before, std::int64_t all) const
{
    const std::string& name = file["name"].asString();
    const std::int64_t size = file["size"].asInt();
    std::ifstream in(Fs::path(path), std::ios::binary);

    if (path.empty() || !in)
    {
        return name + " can't be read";
    }

    int again = 0;
    for (std::int64_t have = file["have"].asInt();;)
    {
        if (m_host.cancelled && m_host.cancelled())
        {
            return kCancelled;
        }

        std::string bytes(std::size_t(std::clamp<std::int64_t>(size - have, 0, part)), '\0');

        in.clear();
        in.seekg(std::streamoff(have));
        in.read(bytes.data(), std::streamsize(bytes.size()));

        if (in.gcount() != std::streamsize(bytes.size()))
        {
            return name + " changed while it was sent";
        }

        const Reply reply =
            sure("PUT", "/admin/uploads/" + id + "/" + std::to_string(number) + "?at=" + std::to_string(have),
                 "application/octet-stream", bytes);

        // 409: a part arrived whose answer got lost. 422: something changed it on the way, and it starts over.
        const bool known = reply.status == 200 || (reply.status == 409 && reply.json["have"].isNumber()) ||
                           (reply.status == 422 && again == 0);
        if (!known)
        {
            return failed(reply, "Sending " + name).message;
        }

        if (reply.status != 200 && ++again > kTries)
        {
            return failed(reply, "Sending " + name).message;
        }

        have = reply.status == 422 ? 0 : reply.json["have"].asInt();

        if (have < 0 || have > size)
        {
            return "The fleet server's answer is not valid.";
        }

        if (m_host.progress)
        {
            m_host.progress(before + have, all);
        }

        if (reply.json["ready"].asBool())
        {
            return {};
        }
    }
}

std::string ServerPublisher::putAll(const Json& upload, const std::map<std::string, std::string>& named) const
{
    const std::int64_t part = upload["part"].asInt();
    const Json::Array& wanted = upload["files"].array();
    std::int64_t all = 0;
    std::int64_t before = 0;

    for (const Json& file : wanted)
    {
        all += file["size"].asInt();
    }

    for (std::size_t i = 0; i < wanted.size(); before += wanted[i++]["size"].asInt())
    {
        if (wanted[i]["ready"].asBool())
        {
            continue;
        }

        const auto it = named.find(wanted[i]["name"].asString());
        const std::string why = put(upload["id"].asString(), i, wanted[i],
                                    it == named.end() ? std::string() : it->second, part, before, all);
        if (!why.empty())
        {
            return why;
        }
    }

    return {};
}

base::Result<ServerPublisher::Release> ServerPublisher::release(BuiltManifest built,
                                                                const std::vector<std::string>& files,
                                                                std::string_view secretKey,
                                                                const std::string& tag) const
{
    if (const std::string why = problem(m_to); !why.empty())
    {
        return base::Error
        {
            Kind::Parse,
            why
        };
    }

    const std::string as = tag.empty() ? "v" + built.version : tag;
    const auto whole = joined(std::move(built), as, secretKey);

    if (!whole)
    {
        return whole.error();
    }

    std::map<std::string, std::string> named;

    for (const std::string& path : files)
    {
        named[Fs::utf8(Fs::path(path).filename())] = path;
    }

    const std::string ask =
        Json().set("manifest", whole->json).set("signature", whole->signature).set("tag", as).dump();
    for (int round = 0; round < kRounds; ++round)
    {
        // more than two only when somebody else sends the same files
        const Reply reply = sure("POST", "/admin/uploads", kJson, ask);

        if (reply.status != 200)
        {
            return failed(reply, "Publishing");
        }

        if (reply.json["done"].asBool())
        {
            return Release
            {
                whole->product,
                whole->version,
                as
            };
        }

        if (reply.json["part"].asInt() <= 0 || reply.json["files"].array().empty())
        {
            return base::Error
            {
                Kind::Http,
                "The fleet server's answer is not valid."
            };
        }

        if (const std::string why = putAll(reply.json, named); !why.empty())
        {
            return base::Error
            {
                why == kCancelled ? Kind::Cancelled : Kind::Io,
                why
            };
        }
    }

    return base::Error
    {
        Kind::Http,
        "Somebody else publishes the same files. Try again."
    };
}

base::Result<ServerPublisher::Icon> ServerPublisher::icon(const std::string& png, const std::string& plain) const
{
    if (const std::string why = problem(m_to); !why.empty())
    {
        return base::Error
        {
            Kind::Parse,
            why
        };
    }

    const Reply reply =
        sure("POST", "/admin/icons", kJson,
             Json().set("png", base::Crypto::toBase64(png)).set("plain", base::Crypto::toBase64(plain)).dump());

    const Icon made
    {
        base::Crypto::sha256Hex(png),
        base::Crypto::sha256Hex(plain)
    };

    if (reply.status != 200)
    {
        return failed(reply, "Uploading the picture");
    }

    if (reply.json["icon"].asString() != made.png || reply.json["icon_plain"].asString() != made.plain)
    {
        return base::Error
        {
            Kind::Http,
            "The fleet server's answer is not valid."
        };
    }

    return made;
}

} // namespace updraft::publish

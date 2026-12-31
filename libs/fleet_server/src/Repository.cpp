#include "Repository.h"

#include "UpdateFolder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/SoftwareIcon.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

using updraft::Catalog;
using updraft::SoftwareIcon;
using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Text;

namespace
{

constexpr std::int64_t kLargestPart = 8 * 1024 * 1024;
constexpr std::int64_t kHeadRoom = 64 * 1024;
constexpr std::chrono::hours kSweepEvery{ 1 };
namespace files = std::filesystem;

} // namespace

Repository::Answer Repository::no(int status, const std::string& why)
{
    return { status, updraft::base::Json().set("message", why).set("ok", false) };
}

bool Repository::older(const files::path& p, std::chrono::hours than)
{
    std::error_code ec;
    const auto at = files::last_write_time(p, ec);

    return !ec && files::file_time_type::clock::now() - at > than;
}

void Repository::start(const Options& o, const std::string& updates, std::size_t maxRequest)
{
    m_opt = o;
    m_folder = updates;
    m_shelf.open(updates);
    m_uploads.open(o, updates, std::min(kLargestPart, std::max(kHeadRoom, std::int64_t(maxRequest) - kHeadRoom)));
}

std::optional<Repository::Answer> Repository::handle(const std::string& method, const std::string& path,
                                                     const std::string& at, const std::string& body, TimePoint now)
{
    const auto parts = Text::split(path, '/'); // "", "admin", what, ...
    const std::string what = parts.size() > 2 ? parts[2] : std::string();

    if (what != "releases" && what != "uploads" && what != "icons")
    {
        return std::nullopt;
    }

    if (m_folder.empty())
    {
        return no(409, "This server hands out no updates (--updates).");
    }

    if (method == "GET")
    {
        return what == "releases" ? list(now) : no(404, "not found");
    }

    const bool removes = what == "releases" && parts.size() == 5;

    if (!m_opt.on && !(removes && m_opt.follows))
    {
        return no(409, "This server takes no uploads (--updates-upload).");
    }

    const auto json = [&body]
    {
        return Json::parse(body).value_or(Json());
    };

    if (what == "icons")
    {
        return icons(json(), now);
    }

    if (removes)
    {
        return remove(parts[3], parts[4], now);
    }

    if (what == "uploads" && parts.size() == 3)
    {
        return m_uploads.begin(json(), now);
    }

    if (what == "uploads" && parts.size() == 5 && method == "PUT")
    {
        return m_uploads.take(parts[3], parts[4], at, body, now);
    }

    if (what == "uploads" && parts.size() == 4)
    {
        return m_uploads.drop(parts[3]);
    }

    return no(404, "not found");
}

Repository::Answer Repository::list(TimePoint now) const
{
    Json all = Json::Array{};

    const Json there = m_shelf.policy();
    const updraft::Trust& trust = m_trust.now();
    for (const auto& [product, tag] : m_shelf.all())
    {
        if (UpdateFolder::plainName(product) && UpdateFolder::plainName(tag))
        {
            all.push(m_shelf.describe(product, tag, there, trust, now));
        }
    }

    return
    {
        200, Json()
                 .set("releases", std::move(all))
                 .set("bytes", m_shelf.bytesIn(m_folder))
                 .set("limit", m_opt.limit)
                 .set("upload", m_opt.on)
                 .set("ok", true)
    };
}

Repository::Answer Repository::remove(const std::string& product, const std::string& tag, TimePoint now)
{
    const std::string folder = m_shelf.releaseOf(product, tag);
    std::error_code ec;

    if (!UpdateFolder::plainName(product) || !UpdateFolder::plainName(tag) ||
        !files::is_directory(Fs::path(folder), ec))
    {
        return no(404, "There is no such release.");
    }

    const Json about = m_shelf.describe(product, tag, m_shelf.policy(), m_trust.now(), now);

    if (about["used"].asBool())
    {
        return no(409, "The policy still names " + product + " " + about["version"].asString() +
                           ". Point the machines to another version first.");
    }

    Fs::remove(folder + "/manifest.json"); // first: a release without it is none

    if (!Fs::removeTree(folder))
    {
        return no(500, "it could not be removed completely");
    }

    files::remove(Fs::path(m_folder + "/releases/" + product), ec); // only when it is empty
    m_audit.changed("release-removed", product + " " + tag, Json().set("bytes", about["bytes"].asInt()), now);
    return { 200, Json().set("ok", true) };
}

Repository::Answer Repository::icons(const Json& body, TimePoint now)
{
    Json out;

    for (const bool plain : { false, true })
    {
        const auto bytes = Crypto::fromBase64Up(body[plain ? "plain" : "png"].asString(),
                                                plain ? SoftwareIcon::kPlainBytes : SoftwareIcon::kMaxPng);
        std::string why =
            bytes ? SoftwareIcon::problem(*bytes, plain) : "expected {\"png\", \"plain\"}, in base64 and not too large";

        if (!why.empty())
        {
            return no(400, "The picture was not taken: " + why + ".");
        }

        const std::string hash = Crypto::sha256Hex(*bytes);
        const std::string file = m_folder + "/" + SoftwareIcon::place(hash, plain);

        if (!Fs::existsAny(file) && m_shelf.bytesIn(m_folder) + std::int64_t(bytes->size()) > m_opt.limit)
        {
            return no(507, "There is no room for it.");
        }

        if (!Fs::makeDirs(m_folder + "/" + SoftwareIcon::kFolder, &why) ||
            !Fs::writeFileAtomic(file, *bytes, Fs::Access::KeepOrShared, &why))
        {
            return no(500, why);
        }

        out.set(plain ? "icon_plain" : "icon", hash);
    }

    m_audit.changed("icon-uploaded", out["icon"].asString().substr(0, 12), Json(), now);
    return { 200, out.set("ok", true) };
}

bool Repository::lacksIcon(const Json& change, bool plain) const
{
    const std::string hash = change["fields"][plain ? "icon_plain" : "icon"].asString();

    return change["do"].asString() == "describe" && updraft::KeyFingerprint::valid(hash) &&
           !Fs::existsAny(m_folder + "/" + SoftwareIcon::place(hash, plain));
}

std::string Repository::missingIcon(const Json& changes) const
{
    for (const Json& change : changes.array())
    {
        if (lacksIcon(change, false) || lacksIcon(change, true))
        {
            return "The picture of " + change["package"].asString() + " is not on this server. Upload it first.";
        }
    }

    return {};
}

void Repository::tick(TimePoint now)
{
    if (!(m_opt.on || m_opt.follows) || now - m_swept < kSweepEvery)
    {
        return;
    }

    m_swept = now;

    m_uploads.forgetOld(now);

    std::error_code ec;
    const auto text = Fs::readFile(m_folder + "/" + Catalog::kName, Catalog::kMaxBytes);
    const auto catalog = text ? Catalog::parse(*text, nullptr) : std::nullopt;

    if (!catalog)
    {
        return;
    }

    std::set<std::string> shown;

    for (const auto& p : catalog->packages)
    {
        shown.insert(p.icon + ".png");
        shown.insert(p.iconPlain + ".raw");
    }

    for (const auto& one : files::directory_iterator(Fs::path(m_folder + "/" + SoftwareIcon::kFolder), ec))
    {
        if (const std::string name = Fs::utf8(one.path().filename());
            SoftwareIcon::isPlace(name) && !shown.count(name) && older(one.path(), Uploads::kKeepUnfinished))
        {
            Fs::remove(Fs::utf8(one.path()));
        }
    }
}

#include "Repository.h"

#include "UpdateFolder.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/publish/ReleaseFolder.h"
#include "updraft/publish/ReleaseJoin.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

using updraft::Catalog;
using updraft::Manifest;
using updraft::SoftwareIcon;
using updraft::StaticLayout;
using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Sha256;
using updraft::base::Text;
using updraft::base::Time;
using updraft::publish::ReleaseFolder;
using updraft::publish::ReleaseJoin;

namespace
{

constexpr std::size_t kMaxManifest = 1 << 20;
constexpr std::int64_t kLargestPart = 8 * 1024 * 1024, kHeadRoom = 64 * 1024;
constexpr std::chrono::hours kSweepEvery{ 1 };
namespace files = std::filesystem;

Repository::Answer no(int status, const std::string& why)
{
    return { status, updraft::base::Json().set("message", why).set("ok", false) };
}

std::string size(std::int64_t bytes)
{
    return Text::bytesIec(double(bytes));
}

bool older(const files::path& p, std::chrono::hours than)
{
    std::error_code ec;
    const auto at = files::last_write_time(p, ec);
    return !ec && files::file_time_type::clock::now() - at > than;
}

} // namespace

bool Repository::Options::limitFrom(const std::string& gib, Options* o)
{
    std::int64_t n = 0;

    if (!Text::toInt64(gib, &n) || n < 1 || n > 1024 * 1024)
    {
        return false;
    }

    o->limit = n << 30;
    return true;
}

std::string Repository::Options::problem(const Options& o, const std::string& updates, const std::string& rootFile)
{
    return o.on && (updates.empty() || rootFile.empty())
               ? "updates-upload needs updates, the folder it fills, and root, which says whose releases count"
               : "";
}

void Repository::start(const Options& o, const std::string& updates, std::size_t maxRequest)
{
    m_opt = o;
    m_folder = updates;
    m_part = std::min(kLargestPart, std::max(kHeadRoom, std::int64_t(maxRequest) - kHeadRoom));
}

bool Repository::Upload::wants(const std::string& sha256) const
{
    return std::ranges::any_of(files,
                               [&](const auto& f)
                               {
                                   return f.second == sha256;
                               });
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

    if (!m_opt.on)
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

    if (what == "releases" && parts.size() == 5)
    {
        return remove(parts[3], parts[4], now);
    }

    if (what == "uploads" && parts.size() == 3)
    {
        return begin(json(), now);
    }

    if (what == "uploads" && parts.size() == 5 && method == "PUT")
    {
        return take(parts[3], parts[4], at, body, now);
    }

    if (what == "uploads" && parts.size() == 4)
    {
        return drop(parts[3]);
    }

    return no(404, "not found");
}

// ---- what is there --------------------------------------------------------------------------------------------------

std::int64_t Repository::bytesIn(const std::string& folder)
{
    std::int64_t sum = 0;

    std::error_code ec;
    for (files::recursive_directory_iterator it(Fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    {
        std::error_code one;
        if (it->is_regular_file(one))
        {
            sum += std::int64_t(it->file_size(one));
        }
    }

    return sum;
}

Repository::Json Repository::policy() const
{
    const auto text = Fs::readFile(m_folder + "/channels.json", 8 * 1024 * 1024);
    return text ? Json::parse(*text).value_or(Json()) : Json();
}

// Anywhere in what the policy says of the product: a channel, a pin, a rollout, what a recall goes back to.
bool Repository::names(const Json& policy, const std::string& product, const std::string& version)
{
    const auto in = [&version](const auto& self, const Json& j) -> bool
    {
        if (j.isString())
        {
            return j.asString() == version;
        }

        if (j.isArray())
        {
            return std::ranges::any_of(j.array(),
                                       [&](const Json& one)
                                       {
                                           return self(self, one);
                                       });
        }

        return j.isObject() && std::ranges::any_of(j.object(),
                                                   [&](const auto& member)
                                                   {
                                                       return member.first == version || self(self, member.second);
                                                   });
    };

    return in(in, policy["products"][product]);
}

Repository::Json Repository::describe(const std::string& product, const std::string& tag, const Json& policy,
                                      const updraft::Trust& trust, TimePoint now) const
{
    const std::string folder = releaseOf(product, tag);
    const auto json = Fs::readFile(folder + "/manifest.json", kMaxManifest),
               signature = Fs::readFile(folder + "/manifest.json.sig", updraft::Signatures::kMaxBytes);
    Json out = Json().set("product", product).set("tag", tag).set("bytes", bytesIn(folder));
    std::string why;
    const auto m = json && signature ? Manifest::fromJson(*json, &why) : std::nullopt;

    if (!m)
    {
        return out.set("problem", why.empty() ? "it is not complete" : why);
    }

    Json platforms = Json::Array{};

    for (const auto& a : m->artifacts)
    {
        platforms.push(a.platform);
    }

    out.set("version", m->version.toString())
        .set("platforms", std::move(platforms))
        .set("used", names(policy, product, m->version.toString()));

    if (m->released)
    {
        out.set("released", Time::toIso(*m->released));
    }

    if (const auto& file = trust.file())
    {
        for (const updraft::Account& a : file->accounts)
        {
            if (updraft::certs::TrustEditor::approvedBy(a, { *json, *signature }))
            {
                out.set("by", a.label.empty() ? a.id : a.label);
            }
        }
    }

    if (why = trust.vouched(updraft::DocumentKind::Release, updraft::Right::kRelease, *json, *signature, now);
        !why.empty())
    {
        out.set("problem", why);
    }

    return out;
}

Repository::Answer Repository::list(TimePoint now) const
{
    Json all = Json::Array{};
    const Json there = policy();
    const updraft::Trust& trust = m_trust.now();
    std::set<std::pair<std::string, std::string>> found;

    std::error_code ec;
    for (const auto& product : files::directory_iterator(Fs::path(m_folder + "/releases"), ec))
    {
        for (const auto& tag : files::directory_iterator(product.path(), ec))
        {
            if (found.size() < kMaxReleases && tag.is_directory(ec))
            {
                found.emplace(Fs::utf8(product.path().filename()), Fs::utf8(tag.path().filename()));
            }
        }
    }

    for (const auto& [product, tag] : found)
    {
        if (UpdateFolder::plainName(product) && UpdateFolder::plainName(tag))
        {
            all.push(describe(product, tag, there, trust, now));
        }
    }

    return
    {
        200, Json()
                 .set("releases", std::move(all))
                 .set("bytes", bytesIn(m_folder))
                 .set("limit", m_opt.limit)
                 .set("upload", m_opt.on)
                 .set("ok", true)
    };
}

Repository::Answer Repository::remove(const std::string& product, const std::string& tag, TimePoint now)
{
    const std::string folder = releaseOf(product, tag);
    std::error_code ec;

    if (!UpdateFolder::plainName(product) || !UpdateFolder::plainName(tag) ||
        !files::is_directory(Fs::path(folder), ec))
    {
        return no(404, "There is no such release.");
    }

    const Json about = describe(product, tag, policy(), m_trust.now(), now);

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

// ---- an upload ------------------------------------------------------------------------------------------------------

std::string Repository::prepare(const Json& body, TimePoint now, Upload* u,
                                std::map<std::string, std::int64_t>* sizes) const
{
    u->json = body["manifest"].asString();
    u->signature = body["signature"].asString();

    if (u->json.empty() || u->signature.empty() || u->json.size() > kMaxManifest)
    {
        return "expected {\"manifest\", \"signature\", \"tag\"}";
    }

    std::string why =
        m_trust.now().vouched(updraft::DocumentKind::Release, updraft::Right::kRelease, u->json, u->signature, now);

    if (!why.empty())
    {
        return "Machines would refuse this release: " + why + ".";
    }

    const auto m = Manifest::fromJson(u->json, &why);

    if (!m)
    {
        return "The manifest is not valid: " + why;
    }

    u->product = m->product;
    u->version = m->version.toString();
    u->tag = body["tag"].asString().empty() ? "v" + u->version : body["tag"].asString();

    for (const std::string* s : { &u->product, &u->tag })
    {
        if (!UpdateFolder::plainName(*s) || !StaticLayout::validSegment(*s))
        {
            return "the product or tag can't be a folder's name";
        }
    }

    const auto need = [&](const std::string& name, const std::string& sha256, std::int64_t bytes)
    {
        if (std::ranges::find(u->files, std::pair(name, sha256)) != u->files.end())
        {
            return;
        }

        if (!UpdateFolder::isAsset(name) || !StaticLayout::validSegment(name) || bytes <= 0)
        {
            why = "'" + name + "' can't be a file of a release";
        }
        else if (u->wants(sha256))
        {
            why = "'" + name + "' is there twice, under two names";
        }
        else if (std::ranges::any_of(u->files,
                                     [&](const auto& f)
                                     {
                                         return f.first == name;
                                     }))
        {
            why = "two files are called '" + name + "'";
        }

        u->files.emplace_back(name, sha256);
        (*sizes)[sha256] = bytes;
    };

    for (const auto& a : m->artifacts)
    {
        if (a.url.empty())
        {
            need(a.asset, a.sha256, a.size);
        }

        for (const auto& d : a.deltas)
        {
            need(d.asset, d.sha256, d.size);
        }
    }

    return why.empty() && u->files.size() > kMaxFiles ? "a release can have " + std::to_string(kMaxFiles) + " files"
                                                      : why;
}

// What is there of them already, from another upload or before a restart, stays.
std::string Repository::expect(const std::map<std::string, std::int64_t>& sizes)
{
    std::map<std::string, File> added;
    std::int64_t coming = 0;

    for (const auto& [sha256, bytes] : sizes)
    {
        if (m_files.count(sha256))
        {
            continue;
        }

        std::error_code ec;
        const auto there = files::file_size(Fs::path(incoming(sha256)), ec);

        File f
        {
            bytes
        };

        f.have = ec || std::int64_t(there) > bytes ? 0 : std::int64_t(there);
        coming += f.size - f.have;
        added.emplace(sha256, std::move(f));
    }

    for (const auto& [sha256, f] : m_files)
    {
        coming += f.size - f.have;
    }

    if (bytesIn(m_folder) + coming > m_opt.limit)
    {
        return "There is no room for it: the folder may hold " + size(m_opt.limit) + ". Remove releases nobody needs.";
    }

    if (Fs::freeBytes(m_folder) - coming < m_opt.keepFree)
    {
        return "There is no room for it on the server's disk.";
    }

    std::string why;
    if (!Fs::makeDirs(m_folder + "/.incoming", &why))
    {
        return why;
    }

    m_files.merge(added);
    return {};
}

Repository::Answer Repository::begin(const Json& body, TimePoint now)
{
    Upload u;
    std::map<std::string, std::int64_t> sizes;

    if (const std::string why = prepare(body, now, &u, &sizes); !why.empty())
    {
        m_audit.approvalRefused("release: " + why, now);
        return no(400, why);
    }

    const std::string id = Crypto::sha256Hex(u.json + '\n' + u.signature + '\n' + u.tag).substr(0, 32);

    if (const auto there = Fs::readFile(releaseOf(u.product, u.tag) + "/manifest.json", kMaxManifest))
    {
        if (*there == u.json)
        {
            return
            {
                200, Json()
                         .set("done", true)
                         .set("product", u.product)
                         .set("version", u.version)
                         .set("tag", u.tag)
                         .set("ok", true)
            };
        }

        if (const std::string why = ReleaseJoin::problem(*there, u.json); !why.empty())
        {
            return no(409, why);
        }

        const auto all = sizes;
        std::erase_if(u.files,
                      [&](const auto& f)
                      {
                          // its files are there and stay
                          const bool has = Fs::existsAny(releaseOf(u.product, u.tag) + "/" + f.first);

                          if (has)
                          {
                              sizes.erase(f.second);
                          }

                          return has;
                      });

        for (const auto& f : u.files)
        {
            sizes.try_emplace(f.second, all.at(f.second)); // two names, one content
        }
    }

    if (!m_uploads.count(id) && m_uploads.size() >= kMaxWaiting)
    {
        return no(429, "Too many uploads are waiting. Finish or give up one of them.");
    }

    if (const std::string why = expect(sizes); !why.empty())
    {
        return no(507, why);
    }

    forgetAllBut(id, u);
    Upload& mine = m_uploads.insert_or_assign(id, std::move(u))
                       .first->second; // the release may have got files since this was begun
    mine.touched = now;

    if (std::ranges::all_of(mine.files,
                            [this](const auto& f)
                            {
                                const auto it = m_files.find(f.second);
                                return it != m_files.end() && it->second.ready;
                            }))
    {
        return place(id, now);
    }

    Json list = Json::Array{};

    for (const auto& [name, sha256] : mine.files)
    {
        const File& f = m_files.at(sha256);
        list.push(Json()
                      .set("name", name)
                      .set("sha256", sha256)
                      .set("size", f.size)
                      .set("have", f.have)
                      .set("ready", f.ready));
    }

    return { 200, Json().set("id", id).set("part", m_part).set("files", std::move(list)).set("ok", true) };
}

std::string Repository::append(File* f, const std::string& path, std::string_view bytes)
{
    std::error_code ec;

    if (f->have == 0)
    {
        files::remove(Fs::path(path), ec);
    }

    std::ofstream out(Fs::path(path), std::ios::binary | std::ios::app);
    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();

    if (!out)
    {
        files::resize_file(Fs::path(path), std::uintmax_t(f->have), ec); // what was there before is good
        return "the server could not write it";
    }

    if (f->checked == f->have)
    {
        f->hash->add(bytes);
        f->checked += std::int64_t(bytes.size());
    }

    f->have += std::int64_t(bytes.size());
    return {};
}

void Repository::check(File* f, const std::string& path)
{
    std::ifstream in(Fs::path(path), std::ios::binary);
    in.seekg(std::streamoff(f->checked));

    std::string piece(1 << 20, '\0');
    for (std::int64_t left = std::min(kCheckAtOnce, f->have - f->checked); left > 0 && in;)
    {
        in.read(piece.data(), std::streamsize(std::min<std::int64_t>(left, std::int64_t(piece.size()))));
        const std::int64_t got = in.gcount();

        if (got <= 0)
        {
            return;
        }

        f->hash->add(std::string_view(piece).substr(0, std::size_t(got)));
        f->checked += got;
        left -= got;
    }
}

Repository::Answer Repository::take(const std::string& id, const std::string& n, const std::string& at,
                                    std::string_view bytes, TimePoint now)
{
    std::int64_t number = 0, from = 0;
    const auto it = m_uploads.find(id);

    if (it == m_uploads.end())
    {
        return no(404, "There is no such upload. Begin it again.");
    }

    if (!Text::toInt64(n, &number) || number < 0 || number >= std::int64_t(it->second.files.size()) ||
        !Text::toInt64(at, &from))
    {
        return no(400, "expected /admin/uploads/<id>/<file>?at=<bytes>");
    }

    const auto& [name, sha256] = it->second.files[std::size_t(number)];
    const auto found = m_files.find(sha256);

    if (found == m_files.end())
    {
        return no(404, "It was used by another release. Start it again.");
    }

    File& f = found->second;
    it->second.touched = now;
    const auto state = [&f](int status, bool ok)
    {
        return Answer
        {
            status,
            Json().set("have", f.have).set("ready", f.ready).set("ok", ok)
        };
    };

    if (f.ready)
    {
        return state(200, true);
    }

    if (from != f.have)
    {
        Answer a = state(409, false);
        a.body.set("message", "wrong upload offset");
        return a;
    }

    if (std::int64_t(bytes.size()) > f.size - f.have)
    {
        return no(400, "that is more than the manifest says");
    }

    if (!bytes.empty())
    {
        if (const std::string why = append(&f, incoming(sha256), bytes); !why.empty())
        {
            return no(507, why);
        }
    }

    if (f.checked < f.have)
    {
        check(&f, incoming(sha256));
    }

    if (f.checked < f.size)
    {
        return state(200, true);
    }

    if (Crypto::toHex(f.hash->finish()) == sha256)
    {
        f.ready = true;
        return state(200, true);
    }

    Fs::remove(incoming(sha256));
    f.startOver();
    return no(422, "What arrived of " + name + " is not what was approved. Send it again.");
}

// The files of an upload that begins again and needs fewer of them.
void Repository::forgetAllBut(const std::string& id, const Upload& now)
{
    const auto before = m_uploads.find(id);

    if (before == m_uploads.end())
    {
        return;
    }

    for (const auto& [name, sha256] : before->second.files)
    {
        const auto other = [&](const auto& u)
        {
            return u.first != id && u.second.wants(sha256);
        };

        if (now.wants(sha256) || std::ranges::any_of(m_uploads, other))
        {
            continue;
        }

        Fs::remove(incoming(sha256));
        m_files.erase(sha256);
    }
}

void Repository::forget(const std::string& id)
{
    const Upload gone = std::move(m_uploads.at(id));
    m_uploads.erase(id);

    for (const auto& [name, sha256] : gone.files)
    {
        if (std::ranges::any_of(m_uploads,
                                [&](const auto& other)
                                {
                                    return other.second.wants(sha256);
                                }))
        {
            continue;
        }

        Fs::remove(incoming(sha256));
        m_files.erase(sha256);
    }
}

Repository::Answer Repository::drop(const std::string& id)
{
    if (!m_uploads.count(id))
    {
        return no(404, "There is no such upload.");
    }

    forget(id);
    return { 200, Json().set("ok", true) };
}

Repository::Answer Repository::place(const std::string& id, TimePoint now)
{
    const Upload& u = m_uploads.at(id);
    std::map<std::string, std::string> move;

    for (const auto& [name, sha256] : u.files)
    {
        move[name] = incoming(sha256);
    }

    std::string why;
    const updraft::publish::BuiltManifest built{ u.product, u.version, u.json, u.signature };
    const bool ok = StaticLayout::writeRelease(m_folder, u.product, u.tag, move, &why, StaticLayout::Take::Move) &&
                    ReleaseFolder::write(m_folder, u.tag, built, {}, &why);

    for (const auto& [name, sha256] : u.files)
    {
        m_files.erase(sha256); // moved: another upload that wants one asks for it again
    }

    const Json done =
        Json().set("done", true).set("product", u.product).set("version", u.version).set("tag", u.tag).set("ok", true);

    if (ok)
    {
        m_audit.changed("release-uploaded", u.product + " " + u.version,
                        Json().set("tag", u.tag).set("files", std::int64_t(u.files.size())), now);
    }

    m_uploads.erase(id);
    return ok ? Answer{ 200, done } : no(500, why + ". Send it once more.");
}

// ---- icons ----------------------------------------------------------------------------------------------------------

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

        const std::string hash = Crypto::sha256Hex(*bytes), file = m_folder + "/" + SoftwareIcon::place(hash, plain);

        if (!Fs::existsAny(file) && bytesIn(m_folder) + std::int64_t(bytes->size()) > m_opt.limit)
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

std::string Repository::missingIcon(const Json& changes) const
{
    for (const Json& c : changes.array())
    {
        for (const bool plain : { false, true })
        {
            const std::string hash = c["fields"][plain ? "icon_plain" : "icon"].asString();
            if (c["do"].asString() == "describe" && updraft::KeyFingerprint::valid(hash) &&
                !Fs::existsAny(m_folder + "/" + SoftwareIcon::place(hash, plain)))
            {
                return "The picture of " + c["package"].asString() + " is not on this server. Upload it first.";
            }
        }
    }

    return {};
}

void Repository::tick(TimePoint now)
{
    if (!m_opt.on || now - m_swept < kSweepEvery)
    {
        return;
    }

    m_swept = now;
    std::vector<std::string> old;

    for (const auto& [id, u] : m_uploads)
    {
        if (now - u.touched > kKeepUnfinished)
        {
            old.push_back(id);
        }
    }

    for (const std::string& id : old)
    {
        forget(id);
    }

    std::error_code ec;

    for (const auto& one : files::directory_iterator(Fs::path(m_folder + "/.incoming"), ec))
    {
        if (!m_files.count(Fs::utf8(one.path().filename())) && older(one.path(), kKeepUnfinished))
        {
            Fs::remove(Fs::utf8(one.path()));
        }
    }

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
            SoftwareIcon::isPlace(name) && !shown.count(name) && older(one.path(), kKeepUnfinished))
        {
            Fs::remove(Fs::utf8(one.path()));
        }
    }
}

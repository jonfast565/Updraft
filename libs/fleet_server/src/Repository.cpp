#include "Repository.h"

#include "UpdateFolder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Signatures.h"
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
constexpr std::int64_t kLargestPart = 8 * 1024 * 1024;
constexpr std::int64_t kHeadRoom = 64 * 1024;
constexpr std::chrono::hours kSweepEvery{ 1 };
namespace files = std::filesystem;

std::string size(std::int64_t bytes)
{
    return Text::bytesIec(double(bytes));
}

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
    const auto matches = [&](const auto& f)
    {
        return f.second == sha256;
    };

    return std::ranges::any_of(files, matches);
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
            const auto matches = [&](const Json& one)
            {
                return self(self, one);
            };

            return std::ranges::any_of(j.array(), matches);
        }

        const auto leadsTo = [&](const auto& member)
        {
            return member.first == version || self(self, member.second);
        };

        return j.isObject() && std::ranges::any_of(j.object(), leadsTo);
    };

    return in(in, policy["products"][product]);
}

std::optional<std::string> Repository::approverOf(const updraft::Trust& trust, const std::string& manifest,
                                                  const std::string& signature)
{
    std::optional<std::string> name;
    const auto& file = trust.file();

    if (!file)
    {
        return name;
    }

    for (const updraft::Account& account : file->accounts)
    {
        if (updraft::certs::TrustEditor::approvedBy(account, { manifest, signature }))
        {
            name = account.label.empty() ? account.id : account.label;
        }
    }

    return name;
}

Repository::Json Repository::describe(const std::string& product, const std::string& tag, const Json& policy,
                                      const updraft::Trust& trust, TimePoint now) const
{
    const std::string folder = releaseOf(product, tag);
    const auto json = Fs::readFile(folder + "/manifest.json", kMaxManifest);
    const auto signature = Fs::readFile(folder + "/manifest.json.sig", updraft::Signatures::kMaxBytes);
    Json out = Json().set("product", product).set("tag", tag).set("bytes", bytesIn(folder));
    std::string why;
    const auto manifest = json && signature ? Manifest::fromJson(*json, &why) : std::nullopt;

    if (!manifest)
    {
        return out.set("problem", why.empty() ? "it is not complete" : why);
    }

    Json platforms = Json::Array{};

    for (const auto& artifact : manifest->artifacts)
    {
        platforms.push(artifact.platform);
    }

    out.set("version", manifest->version.toString())
        .set("platforms", std::move(platforms))
        .set("used", names(policy, product, manifest->version.toString()));

    if (manifest->released)
    {
        out.set("released", Time::toIso(*manifest->released));
    }

    if (const auto approver = approverOf(trust, *json, *signature))
    {
        out.set("by", *approver);
    }

    if (why = trust.vouched(updraft::DocumentKind::Release, updraft::Right::kRelease, *json, *signature, now);
        !why.empty())
    {
        out.set("problem", why);
    }

    return out;
}

void Repository::findTags(const files::path& product, std::set<std::pair<std::string, std::string>>* found)
{
    std::error_code ec;
    for (const auto& tag : files::directory_iterator(product, ec))
    {
        if (found->size() < kMaxReleases && tag.is_directory(ec))
        {
            found->emplace(Fs::utf8(product.filename()), Fs::utf8(tag.path().filename()));
        }
    }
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
        findTags(product.path(), &found);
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

    const auto manifest = Manifest::fromJson(u->json, &why);

    if (!manifest)
    {
        return "The manifest is not valid: " + why;
    }

    u->product = manifest->product;
    u->version = manifest->version.toString();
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

        const auto isNamedSo = [&](const auto& f)
        {
            return f.first == name;
        };

        if (!UpdateFolder::isAsset(name) || !StaticLayout::validSegment(name) || bytes <= 0)
        {
            why = "'" + name + "' can't be a file of a release";
        }
        else if (u->wants(sha256))
        {
            why = "'" + name + "' is there twice, under two names";
        }
        else if (std::ranges::any_of(u->files, isNamedSo))
        {
            why = "two files are called '" + name + "'";
        }

        u->files.emplace_back(name, sha256);
        (*sizes)[sha256] = bytes;
    };

    for (const auto& a : manifest->artifacts)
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

        File file
        {
            bytes
        };

        file.have = ec || std::int64_t(there) > bytes ? 0 : std::int64_t(there);
        coming += file.size - file.have;
        added.emplace(sha256, std::move(file));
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

std::optional<Repository::Answer> Repository::joinExisting(Upload* upload, std::map<std::string, std::int64_t>* sizes)
{
    const std::string folder = releaseOf(upload->product, upload->tag);
    const auto there = Fs::readFile(folder + "/manifest.json", kMaxManifest);

    if (!there)
    {
        return std::nullopt;
    }

    if (*there == upload->json)
    {
        return Answer
        {
            200,
            Json()
                .set("done", true)
                .set("product", upload->product)
                .set("version", upload->version)
                .set("tag", upload->tag)
                .set("ok", true)
        };
    }

    if (const std::string why = ReleaseJoin::problem(*there, upload->json); !why.empty())
    {
        return no(409, why);
    }

    const auto all = *sizes;

    const auto isThere = [&](const auto& file)
    {
        // its files are there and stay
        const bool has = Fs::existsAny(folder + "/" + file.first);

        if (has)
        {
            sizes->erase(file.second);
        }

        return has;
    };

    std::erase_if(upload->files, isThere);

    for (const auto& [name, sha256] : upload->files)
    {
        sizes->try_emplace(sha256, all.at(sha256)); // two names, one content
    }

    return std::nullopt;
}

Repository::Json Repository::progress(const Upload& upload) const
{
    Json list = Json::Array{};

    for (const auto& [name, sha256] : upload.files)
    {
        const File& file = m_files.at(sha256);

        list.push(Json()
                      .set("name", name)
                      .set("sha256", sha256)
                      .set("size", file.size)
                      .set("have", file.have)
                      .set("ready", file.ready));
    }

    return list;
}

Repository::Answer Repository::begin(const Json& body, TimePoint now, const std::string& from)
{
    Upload upload;
    upload.from = from;
    std::map<std::string, std::int64_t> sizes;

    if (const std::string why = prepare(body, now, &upload, &sizes); !why.empty())
    {
        m_audit.approvalRefused("release: " + why, now);
        return no(400, why);
    }

    const std::string id = Crypto::sha256Hex(upload.json + '\n' + upload.signature + '\n' + upload.tag).substr(0, 32);

    if (const auto answer = joinExisting(&upload, &sizes))
    {
        return *answer;
    }

    if (!m_uploads.count(id) && m_uploads.size() >= kMaxWaiting)
    {
        return no(429, "Too many uploads are waiting. Finish or give up one of them.");
    }

    if (const std::string why = expect(sizes); !why.empty())
    {
        return no(507, why);
    }

    forgetAllBut(id, upload);

    Upload& mine = m_uploads.insert_or_assign(id, std::move(upload))
                       .first->second; // the release may have got files since this was begun
    mine.touched = now;

    const auto isReady = [this](const auto& file)
    {
        const auto it = m_files.find(file.second);

        return it != m_files.end() && it->second.ready;
    };

    if (std::ranges::all_of(mine.files, isReady))
    {
        return place(id, now);
    }

    return { 200, Json().set("id", id).set("part", m_part).set("files", progress(mine)).set("ok", true) };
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
    std::int64_t number = 0;
    std::int64_t from = 0;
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

    File& file = found->second;

    it->second.touched = now;

    const auto state = [&file](int status, bool ok)
    {
        return Answer
        {
            status,
            Json().set("have", file.have).set("ready", file.ready).set("ok", ok)
        };
    };

    if (file.ready)
    {
        return state(200, true);
    }

    if (from != file.have)
    {
        Answer answer = state(409, false);

        answer.body.set("message", "wrong upload offset");
        return answer;
    }

    if (std::int64_t(bytes.size()) > file.size - file.have)
    {
        return no(400, "that is more than the manifest says");
    }

    if (!bytes.empty())
    {
        if (const std::string why = append(&file, incoming(sha256), bytes); !why.empty())
        {
            return no(507, why);
        }
    }

    if (file.checked < file.have)
    {
        check(&file, incoming(sha256));
    }

    if (file.checked < file.size)
    {
        return state(200, true);
    }

    if (Crypto::toHex(file.hash->finish()) == sha256)
    {
        file.ready = true;
        return state(200, true);
    }

    Fs::remove(incoming(sha256));
    file.startOver();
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
        const auto matches = [&](const auto& other)
        {
            return other.second.wants(sha256);
        };

        if (std::ranges::any_of(m_uploads, matches))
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
    const Upload& upload = m_uploads.at(id);
    std::map<std::string, std::string> move;

    for (const auto& [name, sha256] : upload.files)
    {
        move[name] = incoming(sha256);
    }

    std::string why;
    const updraft::publish::BuiltManifest built{ upload.product, upload.version, upload.json, upload.signature };
    const bool ok =
        StaticLayout::writeRelease(m_folder, upload.product, upload.tag, move, &why, StaticLayout::Take::Move) &&
        ReleaseFolder::write(m_folder, upload.tag, built, {}, &why);

    for (const auto& [name, sha256] : upload.files)
    {
        m_files.erase(sha256); // moved: another upload that wants one asks for it again
    }

    const Json done = Json()
                          .set("done", true)
                          .set("product", upload.product)
                          .set("version", upload.version)
                          .set("tag", upload.tag)
                          .set("ok", true);

    if (ok)
    {
        Json detail = Json().set("tag", upload.tag).set("files", std::int64_t(upload.files.size()));

        if (!upload.from.empty())
        {
            detail.set("repository", upload.from);
        }

        m_audit.changed(upload.from.empty() ? "release-uploaded" : "release-followed",
                        upload.product + " " + upload.version, std::move(detail), now);
    }

    m_uploads.erase(id);
    return ok ? Answer{ 200, done } : no(500, why + ". Send it once more.");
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

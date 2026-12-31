#include "Uploads.h"

#include "Repository.h"
#include "UpdateFolder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/Manifest.h"
#include "updraft/publish/ReleaseFolder.h"
#include "updraft/publish/ReleaseJoin.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

using updraft::Manifest;
using updraft::StaticLayout;
using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Text;
using updraft::publish::ReleaseFolder;
using updraft::publish::ReleaseJoin;

namespace files = std::filesystem;

std::string Uploads::size(std::int64_t bytes)
{
    return Text::bytesIec(double(bytes));
}

void Uploads::open(const RepositoryOptions& o, const std::string& folder, std::int64_t part)
{
    m_opt = o;
    m_folder = folder;
    m_part = part;
}

bool Uploads::Upload::wants(const std::string& sha256) const
{
    const auto matches = [&](const auto& f)
    {
        return f.second == sha256;
    };

    return std::ranges::any_of(files, matches);
}

std::string Uploads::prepare(const Json& body, TimePoint now, Upload* u,
                             std::map<std::string, std::int64_t>* sizes) const
{
    u->json = body["manifest"].asString();
    u->signature = body["signature"].asString();

    if (u->json.empty() || u->signature.empty() || u->json.size() > ReleaseShelf::kMaxManifest)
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
std::string Uploads::expect(const std::map<std::string, std::int64_t>& sizes)
{
    std::map<std::string, IncomingFile> added;
    std::int64_t coming = 0;

    for (const auto& [sha256, bytes] : sizes)
    {
        if (m_files.count(sha256))
        {
            continue;
        }

        std::error_code ec;
        const auto there = files::file_size(Fs::path(incoming(sha256)), ec);

        IncomingFile file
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

    if (m_shelf.bytesIn(m_folder) + coming > m_opt.limit)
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

std::optional<Uploads::Answer> Uploads::joinExisting(Upload* upload, std::map<std::string, std::int64_t>* sizes)
{
    const std::string folder = m_shelf.releaseOf(upload->product, upload->tag);
    const auto there = Fs::readFile(folder + "/manifest.json", ReleaseShelf::kMaxManifest);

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
        return Repository::no(409, why);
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

Uploads::Json Uploads::progress(const Upload& upload) const
{
    Json list = Json::Array{};

    for (const auto& [name, sha256] : upload.files)
    {
        const IncomingFile& file = m_files.at(sha256);

        list.push(Json()
                      .set("name", name)
                      .set("sha256", sha256)
                      .set("size", file.size)
                      .set("have", file.have)
                      .set("ready", file.ready));
    }

    return list;
}

Uploads::Answer Uploads::begin(const Json& body, TimePoint now, const std::string& from)
{
    Upload upload;
    upload.from = from;
    std::map<std::string, std::int64_t> sizes;

    if (const std::string why = prepare(body, now, &upload, &sizes); !why.empty())
    {
        m_audit.approvalRefused("release: " + why, now);
        return Repository::no(400, why);
    }

    const std::string id = Crypto::sha256Hex(upload.json + '\n' + upload.signature + '\n' + upload.tag).substr(0, 32);

    if (const auto answer = joinExisting(&upload, &sizes))
    {
        return *answer;
    }

    if (!m_uploads.count(id) && m_uploads.size() >= kMaxWaiting)
    {
        return Repository::no(429, "Too many uploads are waiting. Finish or give up one of them.");
    }

    if (const std::string why = expect(sizes); !why.empty())
    {
        return Repository::no(507, why);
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

Uploads::Answer Uploads::take(const std::string& id, const std::string& n, const std::string& at,
                              std::string_view bytes, TimePoint now)
{
    std::int64_t number = 0;
    std::int64_t from = 0;
    const auto it = m_uploads.find(id);

    if (it == m_uploads.end())
    {
        return Repository::no(404, "There is no such upload. Begin it again.");
    }

    if (!Text::toInt64(n, &number) || number < 0 || number >= std::int64_t(it->second.files.size()) ||
        !Text::toInt64(at, &from))
    {
        return Repository::no(400, "expected /admin/uploads/<id>/<file>?at=<bytes>");
    }

    const auto& [name, sha256] = it->second.files[std::size_t(number)];
    const auto found = m_files.find(sha256);

    if (found == m_files.end())
    {
        return Repository::no(404, "It was used by another release. Start it again.");
    }

    IncomingFile& file = found->second;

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
        return Repository::no(400, "that is more than the manifest says");
    }

    if (!bytes.empty())
    {
        if (const std::string why = file.append(incoming(sha256), bytes); !why.empty())
        {
            return Repository::no(507, why);
        }
    }

    if (file.checked < file.have)
    {
        file.check(incoming(sha256));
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
    return Repository::no(422, "What arrived of " + name + " is not what was approved. Send it again.");
}

// The files of an upload that begins again and needs fewer of them.
void Uploads::forgetAllBut(const std::string& id, const Upload& now)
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

void Uploads::forget(const std::string& id)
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

Uploads::Answer Uploads::drop(const std::string& id)
{
    if (!m_uploads.count(id))
    {
        return Repository::no(404, "There is no such upload.");
    }

    forget(id);
    return { 200, Json().set("ok", true) };
}

Uploads::Answer Uploads::place(const std::string& id, TimePoint now)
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
    return ok ? Answer{ 200, done } : Repository::no(500, why + ". Send it once more.");
}

void Uploads::forgetOld(TimePoint now)
{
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
        if (!m_files.count(Fs::utf8(one.path().filename())) && Repository::older(one.path(), kKeepUnfinished))
        {
            Fs::remove(Fs::utf8(one.path()));
        }
    }
}

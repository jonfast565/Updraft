#include "CorpusRecorder.h"

#ifdef UPDRAFT_UDS_CORPUS_RECORD
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>
#endif

namespace updraft::uds
{

#ifndef UPDRAFT_UDS_CORPUS_RECORD

bool CorpusRecorder::active()
{
    return false;
}

void CorpusRecorder::record(const Compile&) {}

#else

namespace
{

namespace fs = std::filesystem;
using base::Fs;
using base::Json;

constexpr std::size_t kMaxEntries = 400;
constexpr std::size_t kMaxBytes = 8 * 1024 * 1024;

std::string corpusDir()
{
    const char* d = std::getenv("UPDRAFT_UDS_CORPUS");

    return d ? d : "";
}

// Stores a file's bytes once, under its hash; returns the hash.
std::string blob(const std::string& data)
{
    const std::string part = base::Crypto::sha256Hex(data).substr(0, 24);

    const std::string path = corpusDir() + "/blobs/" + part;
    if (!Fs::existsAny(path))
    {
        Fs::writeFileAtomic(path, data, Fs::Access::KeepOrShared);
    }

    return part;
}

// A folder tree with modes and content references; false when it is too big to keep.
bool snapshot(const std::string& dir, Json* out)
{
    *out = Json::Array();
    std::error_code ec;

    if (dir.empty() || !fs::is_directory(Fs::path(dir), ec))
    {
        return true;
    }

    std::vector<fs::path> all;

    for (auto it = fs::recursive_directory_iterator(Fs::path(dir), ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        all.push_back(it->path());
    }

    std::sort(all.begin(), all.end());

    if (all.size() > kMaxEntries)
    {
        return false;
    }

    std::size_t bytes = 0;
    for (const fs::path& p : all)
    {
        Json object = Json::Object();

        object.set("path", Fs::utf8(p.lexically_relative(Fs::path(dir))));

        const auto st = fs::symlink_status(p, ec);

        if (fs::is_symlink(st))
        {
            // the target may be outside the tree and gone when the corpus is replayed: say what kind it was
            object.set("link", Fs::utf8(fs::read_symlink(p, ec))).set("linkToDir", fs::is_directory(p, ec));
            out->push(std::move(object));
            continue;
        }

        if (fs::is_directory(st))
        {
            object.set("dir", true);
            out->push(std::move(object));
            continue;
        }

        const auto data = Fs::readFile(Fs::utf8(p), kMaxBytes);

        if (!data || (bytes += data->size()) > kMaxBytes)
        {
            return false; // too big (or unreadable): a partial tree would not replay the same
        }

        object.set("blob", blob(*data)).set("exec", Fs::ownerCanExecute(p, st));
        out->push(std::move(object));
    }

    return true;
}

std::string canonical(const std::string& p)
{
    std::error_code ec;
    const fs::path path = p.empty() ? fs::path() : fs::canonical(Fs::path(p), ec);

    return ec ? std::string() : Fs::utf8(path.generic_u8string()); // '/' on Windows too
}

} // namespace

bool CorpusRecorder::active()
{
    return !corpusDir().empty();
}

void CorpusRecorder::record(const Compile& c)
{
    if (!active() || !Fs::makeDirs(corpusDir() + "/blobs"))
    {
        return;
    }

    Json inc;
    Json pay;

    if (!c.customReader && !snapshot(c.includeRoot, &inc))
    {
        return; // the default reader reads the include tree from disk
    }

    if (!snapshot(c.payloadDir, &pay))
    {
        return;
    }

    Json defines = Json::Object();
    Json reads = Json::Object();
    Json diags = Json::Array();

    for (const auto& [k, v] : c.defines)
    {
        defines.set(k, v);
    }

    for (const auto& [k, v] : c.reads)
    {
        reads.set(k, v ? Json(blob(*v)) : Json());
    }

    for (const std::string& d : c.diagnostics)
    {
        diags.push(d);
    }

    Json rec = Json::Object();

    rec.set("name", c.name)
        .set("source", blob(c.source))
        .set("target", c.target)
        .set("defines", std::move(defines))
        .set("includeRoot", c.includeRoot)
        .set("includeRootCanonical", canonical(c.includeRoot))
        .set("payloadDir", c.payloadDir)
        .set("payloadDirCanonical", canonical(c.payloadDir))
        .set("customReader", c.customReader)
        .set("reads", std::move(reads))
        .set("includeTree", std::move(inc))
        .set("payloadTree", std::move(pay))
        .set("diagnostics", std::move(diags))
        .set("program", c.programJson ? Json(*c.programJson) : Json());

    const std::string bytes = rec.dump();

    Fs::writeFileAtomic(corpusDir() + "/" + base::Crypto::sha256Hex(bytes).substr(0, 24) + ".json", bytes,
                        Fs::Access::KeepOrShared);
}

#endif

} // namespace updraft::uds

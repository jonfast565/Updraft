#include "Payload.h"
#include "ScriptText.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <algorithm>
#include <system_error>

namespace updraft::uds
{

namespace fs = std::filesystem;
using base::Json;

std::string PayloadDisk::fromDisk(const fs::path& p)
{
    const std::string name = ScriptText::read(base::Fs::utf8(p.generic_u8string())); // '/' on Windows too
#ifdef __APPLE__
    return base::Text::nfc(name);
#else
    return name;
#endif
}

std::optional<fs::path> PayloadDisk::toDisk(const std::string& name)
{
    if (name.find('\0') != std::string::npos)
    {
        return std::nullopt;
    }

#ifdef __APPLE__
    return base::Fs::path(base::Text::nfd(name));
#else
    return base::Fs::path(name);
#endif
}

std::string PayloadDisk::canonical(const std::string& path)
{
    const auto p = toDisk(path);
    std::error_code ec;
    const fs::path c = p ? fs::canonical(*p, ec) : fs::path();
    return !p || ec ? std::string() : fromDisk(c);
}

bool PayloadDisk::isFile(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);
    return p && fs::is_regular_file(*p, ec);
}

bool PayloadDisk::isDir(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);
    return p && fs::is_directory(*p, ec);
}

bool PayloadDisk::isSymLink(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);
    return p && fs::is_symlink(fs::symlink_status(*p, ec));
}

bool PayloadDisk::ownerCanExecute(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);

    if (!p)
    {
        return false;
    }

    const fs::file_status s = fs::status(*p, ec);
    return !ec && base::Fs::ownerCanExecute(*p, s);
}

std::vector<std::string> PayloadDisk::list(const std::string& dir)
{
    std::vector<std::string> names;
    const auto p = toDisk(dir);

    if (!p)
    {
        return names;
    }

    std::error_code ec;
    for (fs::directory_iterator it(*p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec))
    {
        names.push_back(fromDisk(it->path().filename()));
    }

    return names;
}

void PayloadDisk::walk(const std::string& dir, std::vector<std::string>* out, int depth)
{
    if (depth > 256)
    {
        return; // deeper than any real payload; a loop cannot form without following links
    }

    for (const std::string& name : list(dir))
    {
        const std::string p = dir + '/' + name;
        out->push_back(p);

        if (isDir(p) && !isSymLink(p))
        {
            walk(p, out, depth + 1);
        }
    }
}

bool PayloadFiles::Utf16Less::operator()(const std::string& a, const std::string& b) const
{
    return ScriptText::utf16Less(a, b);
}

PayloadFiles::PayloadFiles(std::string root, const Request& request)
    : m_root(std::move(root)),
      m_request(request)
{
    for (const std::string& x : request.excludes)
    {
        m_excludes.push_back(base::Regex::fromWildcard(x, false));
    }
}

bool PayloadFiles::resolve(const std::string& payloadDir, const Request& request, Json::Array* out, std::string* error)
{
    const std::string root = PayloadDisk::canonical(payloadDir);

    if (root.empty())
    {
        *error = ScriptText::fmt("payload directory '%1' does not exist", { payloadDir });
        return false;
    }

    PayloadFiles files(root, request);

    for (const std::string& pattern : request.sources)
    {
        if (files.source(pattern))
        {
            continue;
        }

        *error = files.m_error;
        return false;
    }

    for (auto& [dest, entry] : files.m_byDest)
    {
        out->push_back(std::move(entry));
    }

    return true;
}

bool PayloadFiles::fail(std::string why)
{
    m_error = std::move(why);
    return false;
}

bool PayloadFiles::excluded(const std::string& rel) const
{
    const std::string name = ScriptText::fileName(rel);
    return std::any_of(m_excludes.begin(), m_excludes.end(),
                       [&](const auto& x)
                       {
                           return x && (x->matchesWhole(rel) || x->matchesWhole(name));
                       });
}

// One source: the entries of its folder whose names match its last part (case-insensitively, as a name filter), in
// name order.
bool PayloadFiles::source(const std::string& pattern)
{
    const std::size_t slash = pattern.rfind('/');
    const std::string parentRel = slash == std::string::npos ? std::string() : pattern.substr(0, slash);
    const std::string namePattern = slash == std::string::npos ? pattern : pattern.substr(slash + 1);
    const std::string parentAbs = parentRel.empty() ? m_root : m_root + '/' + parentRel;

    if (!PayloadDisk::isDir(parentAbs))
    {
        return fail(ScriptText::fmt("File: no files match '%1'", { pattern }));
    }

    const auto filter = base::Regex::fromWildcard(namePattern, true);
    std::vector<std::string> names;

    for (std::string& n : PayloadDisk::list(parentAbs))
    {
        const std::string abs = parentAbs + '/' + n;
        if ((namePattern == "*" || (filter && filter->matchesWhole(n))) &&
            (PayloadDisk::isFile(abs) || PayloadDisk::isDir(abs)))
        {
            names.push_back(std::move(n));
        }
    }

    std::sort(names.begin(), names.end(), ScriptText::utf16Less);
    int matches = 0;

    for (const std::string& name : names)
    {
        if (!entry(parentRel, parentAbs, name, &matches))
        {
            return false;
        }
    }

    if (matches == 0)
    {
        return fail(ScriptText::fmt("File: no files match '%1'", { pattern }));
    }

    const bool single = matches == 1 && m_request.sources.size() == 1 && !m_request.recursive;
    if (!m_request.oname.empty() && !single)
    {
        return fail("/oname needs exactly one matching file");
    }

    return true;
}

bool PayloadFiles::entry(const std::string& parentRel, const std::string& parentAbs, const std::string& name,
                         int* matches)
{
    const std::string relFromRoot = (parentRel.empty() ? std::string() : parentRel + '/') + name;

    if (excluded(relFromRoot))
    {
        return true;
    }

    const std::string abs = parentAbs + '/' + name;

    if (PayloadDisk::isDir(abs))
    {
        if (!m_request.recursive)
        {
            return true;
        }

        ++*matches;
        return folder(relFromRoot, abs, name);
    }

    ++*matches;

    if (!m_request.oname.empty() && (*matches > 1 || m_request.sources.size() > 1 || m_request.recursive))
    {
        return fail("/oname needs exactly one matching file");
    }

    return addFile(abs, m_request.oname.empty() ? name : m_request.oname);
}

// A folder with /r: it and everything below it, links included as entries (and refused as files).
bool PayloadFiles::folder(const std::string& relFromRoot, const std::string& abs, const std::string& name)
{
    Json::Object dir;
    dir["dir"] = name;
    m_byDest[name] = Json(std::move(dir));
    std::vector<std::string> found;
    PayloadDisk::walk(abs, &found);
    std::sort(found.begin(), found.end(), ScriptText::utf16Less);

    for (const std::string& path : found)
    {
        const std::string sub = path.substr(abs.size() + 1);

        if (excluded(relFromRoot + '/' + sub))
        {
            continue;
        }

        const std::string dest = name + '/' + sub;
        if (PayloadDisk::isDir(path) && !PayloadDisk::isSymLink(path))
        {
            Json::Object o;
            o["dir"] = dest;
            m_byDest[dest] = Json(std::move(o));
        }
        else if (!addFile(path, dest))
        {
            return false;
        }
    }

    return true;
}

bool PayloadFiles::addFile(const std::string& abs, const std::string& dest)
{
    if (PayloadDisk::isSymLink(abs))
    {
        return fail(ScriptText::fmt("payload contains a symlink: %1", { abs }));
    }

    const std::string canon = PayloadDisk::canonical(abs);

    if (!canon.starts_with(m_root + '/'))
    {
        return fail(ScriptText::fmt("'%1' resolves outside the payload", { abs }));
    }

    if (m_byDest.count(dest))
    {
        return fail(ScriptText::fmt("two sources map to the same destination '%1'", { dest }));
    }

    const auto disk = PayloadDisk::toDisk(canon);
    std::error_code ec;
    const std::uintmax_t size = disk ? std::filesystem::file_size(*PayloadDisk::toDisk(abs), ec) : 0;
    const auto digest = disk ? base::Sha256::file(base::Fs::utf8(*disk)) : std::nullopt;

    if (!digest)
    {
        return fail(ScriptText::fmt("cannot read '%1'", { abs }));
    }

    Json::Object o;
    o["src"] = canon.substr(m_root.size() + 1);
    o["dest"] = dest;
    o["size"] = Json(static_cast<std::int64_t>(ec ? 0 : size));
    o["sha256"] = base::Crypto::toHex(*digest);
    o["mode"] = PayloadDisk::ownerCanExecute(abs) ? 0755 : 0644;
    m_byDest[dest] = Json(std::move(o));
    return true;
}

} // namespace updraft::uds

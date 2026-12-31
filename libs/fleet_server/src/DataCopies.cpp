#include "DataCopies.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/db/Database.h"

#include <algorithm>
#include <filesystem>

using updraft::base::Fs;
using updraft::base::Text;
using updraft::base::TrustedPath;
namespace fs = std::filesystem;

std::vector<std::string> DataCopies::all(const std::string& file)
{
    const fs::path at = Fs::path(file);
    const std::string start = Fs::utf8(at.filename()) + ".before-";
    std::vector<std::pair<fs::file_time_type, std::string>> found;

    std::error_code ec;
    for (fs::directory_iterator it(at.has_parent_path() ? at.parent_path() : fs::path("."), ec), end; !ec && it != end;
         it.increment(ec))
    {
        const bool ours =
            Fs::utf8(it->path().filename()).starts_with(start) && it->is_regular_file(ec) && !it->is_symlink(ec);
        if (ours)
        {
            found.emplace_back(it->last_write_time(ec), Fs::utf8(it->path()));
        }
    }

    std::ranges::sort(found, std::greater{});

    std::vector<std::string> out;

    for (auto& [when, name] : found)
    {
        out.push_back(std::move(name));
    }

    return out;
}

// Through SQLite, so that what is still in its journal comes along. It holds password hashes: it is made where nobody
// else can look.
std::string DataCopies::copy(const std::string& file, const std::string& to)
{
    std::string why;
    const std::string dir = to + ".part";
    const std::string part = dir + "/copy";

    Fs::removeTree(dir);

    if (!TrustedPath::makePrivateDir(dir, 0700, &why))
    {
        return why;
    }

    const auto db = updraft::db::Database::open("sqlite:" + file, &why);
    const bool made = db && db->execute("VACUUM INTO ?", { part });

    if (db && !made)
    {
        why = db->lastError();
    }

    if (!made && why.empty())
    {
        why = "it can't be read";
    }

    std::error_code ec;

    if (made && TrustedPath::restrictToOwner(part, &why))
    {
        fs::rename(Fs::path(part), Fs::path(to), ec);
    }

    if (ec)
    {
        why = ec.message();
    }

    Fs::removeTree(dir);
    return why;
}

std::string DataCopies::before(const std::string& file, const std::string& version)
{
    if (file.empty())
    {
        return {};
    }

    const auto last = Fs::readFile(noteFile(file), 256, nullptr);
    if (last && Text::trimmed(*last) == version)
    {
        return {};
    }

    std::error_code ec;
    const bool data = fs::is_regular_file(Fs::path(file), ec) && fs::file_size(Fs::path(file), ec) > 0;
    if (data)
    {
        if (const std::string why = copy(file, file + ".before-" + version); !why.empty())
        {
            return why;
        }

        const auto copies = all(file);
        for (std::size_t i = kKept; i < copies.size(); ++i)
        {
            Fs::remove(copies[i]);
        }
    }

    std::string why;

    Fs::writeFileAtomic(noteFile(file), version + "\n", Fs::Access::Private, &why);
    return why;
}

#include "updraft/base/Fs.h"

#include <filesystem>
#include <fstream>
#include <random>

namespace fs = std::filesystem;

namespace updraft::base {

namespace {
fs::path utf8Path(const std::string &p) { return fs::path(std::u8string(p.begin(), p.end())); }
bool fail(std::string *err, std::string why)
{
    if (err) *err = std::move(why);
    return false;
}
} // namespace

bool Fs::existsAny(const std::string &path)
{
    std::error_code ec;
    return fs::symlink_status(utf8Path(path), ec).type() != fs::file_type::not_found && !ec;
}

std::optional<std::string> Fs::readFile(const std::string &path, std::size_t maxBytes, std::string *err)
{
    std::ifstream in(utf8Path(path), std::ios::binary);
    if (!in) { fail(err, "cannot open " + path); return std::nullopt; }
    std::string data;
    char buf[65536];
    while (in.read(buf, sizeof buf) || in.gcount() > 0) {
        data.append(buf, static_cast<std::size_t>(in.gcount()));
        if (data.size() > maxBytes) { fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes"); return std::nullopt; }
    }
    if (in.bad()) { fail(err, "cannot read " + path); return std::nullopt; }
    return data;
}

bool Fs::writeFileAtomic(const std::string &path, std::string_view data, std::string *err)
{
    const fs::path target = utf8Path(path);
    std::random_device rd;
    fs::path tmp = target;
    tmp += ".tmp-" + std::to_string(rd());
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return fail(err, "cannot create " + tmp.string());
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.flush();
        if (!out) {
            std::error_code ec;
            fs::remove(tmp, ec);
            return fail(err, "cannot write " + tmp.string());
        }
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return fail(err, "cannot replace " + path);
    }
    return true;
}

bool Fs::makeDirs(const std::string &dir, std::string *err)
{
    std::error_code ec;
    fs::create_directories(utf8Path(dir), ec);
    if (ec) return fail(err, "cannot create " + dir + ": " + ec.message());
    return true;
}

} // namespace updraft::base

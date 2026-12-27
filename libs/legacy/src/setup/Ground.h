// +--------------------------------------------------------------------------------------------------+
// | File:        Ground.h                                                                            |
// | Description: A computer's files under the one way of writing paths that scripts use: UTF-8 with  |
// |              '/', "C:/Program Files/Acme", "/Macintosh HD/Acme".                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// A computer's files under the one way of writing paths that scripts use: UTF-8 with '/', "C:/Program Files/Acme",
// "/Macintosh HD/Acme".
class Ground
{
public:
    Ground(Host& host, Computer& computer)
        : host(host),
          computer(computer)
    {}

    Host& host;
    Computer& computer;
    using Kind = Computer::Kind;
    std::function<void(std::int64_t)> copied; // so many bytes more, while copy() is at it

    static std::string clean(std::string_view path); // '\' is '/', no "." or "..", nothing at the end
    static bool absolute(std::string_view path);
    static std::string folderOf(const std::string& path); // "" at the top

    static std::string nameOf(const std::string& path) { return path.substr(path.rfind('/') + 1); }

    static bool inside(const std::string& path,
                       const std::string& folder); // or the folder itself; letters' case does not matter

    std::string native(const std::string& path) const;
    std::string written(const std::string& path) const; // with the system's own separators, still UTF-8
    std::string script(const std::string& native) const;
    std::string impossible(const std::string& name) const; // "" or why no file can have this name here

    Kind kind(const std::string& path) const { return computer.kind(native(path)); }

    bool there(const std::string& path) const { return kind(path) != Kind::None; }

    std::optional<std::vector<std::string>> list(const std::string& folder) const;

    // Whatever changes something first asks whether the path leads where it seems to.
    bool safe(const std::string& path, bool followed = false) const { return !computer.misled(native(path), followed); }

    bool makeFolder(const std::string& path) { return safe(path, true) && host.makeFolder(native(path)); }

    bool removeFolder(const std::string& path) { return safe(path) && computer.removeFolder(native(path)); }

    bool remove(const std::string& path) { return safe(path) && host.remove(native(path)); }

    bool rename(const std::string& from, const std::string& to)
    {
        return safe(from) && safe(to) && host.rename(native(from), native(to));
    }

    bool setMode(const std::string& path, int mode) { return safe(path, true) && computer.setMode(native(path), mode); }

    bool makeLink(const std::string& target, const std::string& path)
    {
        return safe(path) && computer.makeLink(target, native(path));
    }

    // Renames, or copies where that cannot be: the new one is whole before the old one goes.
    bool move(const std::string& from, const std::string& to);
    bool copy(const std::string& from, const std::string& to, bool fromPackage = false,
              std::string* sha256 = nullptr);          // *sha256 stays "" for a file that is more than its bytes
    std::string sha256(const std::string& path) const; // "" when it cannot be read
    std::optional<std::string> read(const std::string& path, std::string* why) const;
    bool write(const std::string& path, std::string_view bytes, std::string* why);

private:
    static constexpr std::size_t kMaxText = 4 * 1024 * 1024;
};

} // namespace updraft::legacy

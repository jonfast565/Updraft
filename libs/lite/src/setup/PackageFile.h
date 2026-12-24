#pragma once
#include "Ground.h"
#include "updraft/uds/Program.h"

#include <map>
#include <optional>
#include <string>

namespace updraft::lite {

// An Updraft package (.upkg, compressed with gzip) unpacked: its script, and its files under numbers, because the names they
// will have may not be possible in the folder they wait in.
class PackageFile {
public:
    struct Item {
        std::string file;        // where it lies now, "" for a folder
        std::int64_t size = 0;
        int mode = 0644;
    };
    // "" or why it cannot be used here. The bytes were verified before: this guards against a mistake, not against an attacker.
    std::string unpack(Ground &ground, const std::string &file, const std::string &folder);

    std::string product, version, platform;
    std::optional<uds::Program> program;
    std::map<std::string, Item> items;   // by the path in the package

private:
    class Reader;
};

} // namespace updraft::lite

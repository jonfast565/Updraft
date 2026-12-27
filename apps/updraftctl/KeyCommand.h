// +--------------------------------------------------------------------------------------------------+
// | File:        KeyCommand.h                                                                        |
// | Description: updraftctl key import|show|remove|backup|restore|github: the signing keys saved on  |
// |              this computer, which every other command and the console then use without being     |
// |              given a file.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/KeyRing.h"

#include <functional>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

// updraftctl key import|show|remove|backup|restore|github: the signing keys saved on this computer, which every other
// command and the console then use without being given a file. Prints what is public about a key, never the key.
class KeyCommand
{
public:
    struct World
    {
        updraft::keys::KeyRing& ring;
        std::ostream& out;
        std::ostream& err;
        std::function<std::optional<std::string>(const std::string& prompt, std::string* why)>
            ask; // a secret, typed unseen
    };

    static int run(const std::vector<std::string>& args);
    static int run(const std::vector<std::string>& args, const World& world);

private:
    static int import(const std::string& file, const World& w);
    static int backup(const std::string& file, const World& w);
    static int restore(const std::string& file, const World& w);
    static int github(const std::string& api, bool forget, const World& w);
    static int show(bool json, const World& w);
    static int remove(const std::string& id, bool sure, const World& w);
};

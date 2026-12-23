#pragma once
#include "updraft/keys/KeyRing.h"

#include <iosfwd>
#include <string>
#include <vector>

// updraftctl key import|show|remove: the signing keys saved on this computer, which every other command and the console
// then use without being given a file. Prints what is public about a key, never the key.
class KeyCommand {
public:
    struct World {
        updraft::keys::KeyRing &ring;
        std::ostream &out, &err;
    };
    static int run(const std::vector<std::string> &args);
    static int run(const std::vector<std::string> &args, const World &world);

private:
    static int import(const std::string &file, updraft::keys::Role role, const World &w);
    static int show(bool json, const World &w);
    static int remove(const std::string &id, bool sure, const World &w);
};

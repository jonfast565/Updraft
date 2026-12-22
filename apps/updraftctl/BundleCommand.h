#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Collect.h"

#include <functional>
#include <optional>
#include <string>

// updraftctl fleet files, and the names of `push --action collect`: files a machine sent back, sealed to the signing key.
class BundleCommand {
public:
    using Call = std::function<std::optional<updraft::base::Json>(const std::string &path, std::string *error)>;   // a GET of the admin API

    // The --entry names and the key the files are sealed to; "" in *why when they are fine.
    static updraft::fleet::Collect wanted(const updraft::base::CommandLine &p, const std::string &signingKey, std::string *why);
    static int save(const updraft::base::CommandLine &p, const Call &call);

private:
    // The output's "file" pieces, joined.
    static std::optional<std::string> pieces(const std::string &command, const std::string &machine, const Call &call, std::string *why);
};

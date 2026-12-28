// +--------------------------------------------------------------------------------------------------+
// | File:        Snippets.h                                                                          |
// | Description: The snippet files of one product, and the rules for what goes into them.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Backend.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpEnv.h"

namespace updraft::uds
{

// The snippet files of one product, and the rules for what goes into them.
class Snippets
{
public:
    static bool asciiAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

    static bool asciiAlnum(char c) { return asciiAlpha(c) || (c >= '0' && c <= '9'); }

public:
    // The product id with anything but [A-Za-z0-9_.-] replaced, one '_' per UTF-16 unit.
    static std::string productId(const OpEnv& env);

    static bool backendFor(const OpEnv& env, const std::string& scope, bool forPath, Backend* b, std::string* err);

    static std::string readSmall(const std::string& file)
    {
        std::string raw;
        std::string err;

        return Files::readFileLimited(file, 1 << 20, &raw, &err) ? raw : std::string();
    }

    static EnvSnippet load(const Backend& b)
    {
        const std::string raw = readSmall(b.file);

        return b.pathsD ? EnvSnippet::fromPathsD(raw) : EnvSnippet::fromShell(raw);
    }

    // Journaled write of the generated file; removes it when the model became empty.
    static bool commit(OpEnv& env, const std::string& op, const std::vector<std::string>& args, const Backend& b,
                       const EnvSnippet& m, std::string* err);
};

} // namespace updraft::uds

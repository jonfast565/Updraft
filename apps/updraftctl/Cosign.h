#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandReview.h"

#include <functional>
#include <optional>
#include <string>

// updraftctl fleet pending|cosign|decline, and the first half of `push --cosign`: commands that two people sign.
class Cosign {
public:
    // One call of the server's admin API; nullopt (and *error) when it fails.
    using Call = std::function<std::optional<updraft::base::Json>(const std::string &method, const std::string &path, const std::string &body, std::string *error)>;
    struct Options {
        std::string id;         // the command (cosign, decline)
        std::string keyFile;    // the signing key (cosign)
        std::string keysFile;   // the operators' public keys: command_keys and require_cosign ("" = $UPDRAFT_COMMAND_KEYS)
        bool yes = false;       // do not ask
        bool json = false;
    };
    Cosign(Call call, Options o) : m_call(std::move(call)), m_opt(std::move(o)) {}

    int pending() const;
    int cosign() const;
    int decline() const;

    // The keys file, when one is named; an empty list (and "" in *error) when none is.
    static updraft::fleet::CommandKeys keys(const std::string &file, std::string *error);
    // Why this push cannot work as asked, going by the keys file ("" = it can, or there is no file to tell).
    static std::string pushProblem(const updraft::fleet::CommandKeys &keys, updraft::fleet::CommandAction action, const std::string &secretKey, bool cosign);
    // Signs `c` first and leaves it waiting on the server.
    static int pushFirst(const Call &call, const updraft::fleet::Command &c, const std::string &secretKey, bool dryRun);
    static std::int64_t highestWaitingSerial(const updraft::base::Json &answer);   // of GET /admin/pending

private:
    std::optional<std::vector<updraft::fleet::CommandReview>> waiting(std::string *error, updraft::base::Json *raw = nullptr) const;
    static void print(const updraft::fleet::CommandReview &r);
    bool confirmed(const std::string &question) const;

    Call m_call;
    Options m_opt;
};

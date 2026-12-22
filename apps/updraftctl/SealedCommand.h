#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/sealed_script/KnownMachines.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// Encrypted scripts (fleet push --encrypt): who can read them, and their output opened again.
class SealedCommand {
public:
    // What --encrypt needs besides the script, from the `machines` of GET /admin/machines. nullopt (and *why) when some machine
    // could not read it. Says on stderr which keys are new here.
    static std::optional<SealedCommand> prepare(const updraft::base::Json &machines, const updraft::fleet::CommandTarget &target, std::string signingKey, std::string *why);
    updraft::fleet::BuiltCommand seal(updraft::fleet::BuiltCommand built) const;
    bool remember(std::string *why);                                  // once it is sent
    std::string next(const std::string &server, const std::string &id) const;   // how to read its output

    // Opens answers with --key (or UPDRAFT_SIGNING_KEY) when there is one. nullptr and *why for a key that can't be read.
    static std::shared_ptr<updraft::sealed_script::PageReader> reader(const updraft::base::CommandLine &p, std::string *why);
    static int machineKeys(const std::vector<std::string> &args);     // fleet machine-keys [--forget ID]

private:
    static std::string keysFile();                                    // $UPDRAFT_MACHINE_KEYS, else the one shared with the console
    updraft::sealed_script::KnownMachines m_known{keysFile()};
    updraft::sealed_script::Recipients m_to;
    std::string m_key;
};

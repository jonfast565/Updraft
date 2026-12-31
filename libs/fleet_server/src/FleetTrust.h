// +--------------------------------------------------------------------------------------------------+
// | File:        FleetTrust.h                                                                        |
// | Description: What this server knows of who may sign: the fleet's root certificate (--root) and   |
// |              the trust file in its update folder.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/model/Trust.h"

#include <optional>
#include <string>
#include <vector>

// What this server knows of who may sign: the fleet's root certificate (--root) and the trust file in its update
// folder. With both it turns away commands no machine would take, and can tell whether a second signature is genuine.
// Agents never rely on that: each checks for itself.
class FleetTrust
{
public:
    struct Options
    {
        std::string rootFile;  // PEM; "" = this server only passes on
        std::string trustFile; // trust.json, its signature beside it
    };

    bool start(const Options& o, std::string* err);

    bool hasRoot() const { return !m_trust.root().empty(); }

    std::vector<updraft::certs::Certificate>
    roots();                     // every root this fleet has had since --root, for what was signed under an earlier one
    const updraft::Trust& now(); // reads the file again: somebody may have published a newer one

    // Whose signatures these are; its error when nobody counts, or one of them is not genuine.
    updraft::Trust::Verdict approversOf(const updraft::fleet::CommandEnvelope& e, updraft::base::TimePoint now);

    const std::string& problem() const
    {
        return m_problem;
    } // why the file in the folder is not used, "" = it is, or there is none

private:
    std::string m_file;
    std::string m_problem;
    updraft::Trust m_trust;
    std::optional<updraft::certs::Certificate> m_root;
};

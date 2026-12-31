// +--------------------------------------------------------------------------------------------------+
// | File:        InstallRecord.h                                                                     |
// | Description: The record of an installation, in the folder it was installed into: the program     |
// |              that removes it, its log, the choices that Modify and Repair need, and maybe the    |
// |              package and the activated seat.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/setup/LoadedPackage.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Undo.h"

#include <string>
#include <vector>

namespace updraft::setup
{

// The record of an installation, in the folder it was installed into: the program that removes it, its log, the choices
// that Modify and Repair need, and maybe the package and the activated seat.
class InstallRecord
{
public:
    // What an install leaves in it.
    struct Content
    {
        const LoadedPackage& package;
        const InstallLog& log;
        base::Json sections;       // the chosen ones
        base::Json answers;        // never the license key
        std::string activation;    // "online" | "offline" | ""
        std::string activatedKey;  // only its hash is kept
        std::string packageToKeep; // for Modify; "" = none
    };

    explicit InstallRecord(const std::string& dir);

    const std::string& folder() const { return m_folder; }

    bool read(std::string* programText, std::string* logText, std::string* err) const;
    base::Json state() const;
    bool hasState() const;
    bool copyKeptPackage(const std::string& to, std::string* err) const; // into a place that nobody else can change
    bool hasMoreThan(const uds::Program& program) const;                 // it names a section that this program lacks

    uds::Undo::List undo(uds::Journal* journal, uds::RunResult* result) const; // puts back what is there now
    // A failure here is reported, not fatal: the product is installed, only automatic uninstall is unavailable.
    void write(const Content& content, uds::RunResult* result) const;

    void freeSeat(uds::Host* host, uds::RunResult* r) const;
    void remove() const;

private:
    bool isOf(const std::string& program, const std::string& log, std::string* err) const;
    base::Json stateOf(const Content& content, const std::string& program, const std::string& log) const;
    void keepPackage(const std::string& package, uds::RunResult* result) const;
    void writeSeat(const Content& content, uds::RunResult* result) const;

    std::string m_dir;
    std::string m_folder;
};

} // namespace updraft::setup

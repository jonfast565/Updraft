// +--------------------------------------------------------------------------------------------------+
// | File:        FakeInstallerSystem.h                                                               |
// | Description: A system for an installer: a client is a file whose text is its version, and a      |
// |              service is only remembered.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/legacy/InstallerSystem.h"

#include <string>
#include <vector>

using namespace updraft;

// A system for an installer: a client is a file whose text is its version, and a service is only remembered.
class FakeInstallerSystem : public legacy::InstallerSystem
{
public:
    std::string refusal() const override { return refuses; }

    std::string folder() const override { return suggested; }

    std::string folderProblem(const std::string& folder) const override
    {
        return folder.starts_with("/") ? "" : "Write the whole path.";
    }

    std::string installed(const std::string& folder) const override
    {
        return base::Fs::readFile(folder + "/client.exe", 100).value_or("");
    }

    std::string fleetFile() const override { return beside; }

    std::vector<std::string> sections(bool starts) const override
    {
        std::vector<std::string> out{ starts ? "SEC_START" : "SEC_NO_START" };

        if (menu)
        {
            out.emplace_back("SEC_MENU");
        }

        return out;
    }

    std::string stop(const std::string&) override
    {
        done.emplace_back("stop");
        return stays;
    }

    void resume(const std::string&) override { done.emplace_back("resume"); }

    std::string prepare(const std::string& folder) override { return base::Fs::makeDirs(folder) ? "" : "no folder"; }

    std::string proof(const std::string& folder, const std::string& version) override
    {
        return installed(folder) == version && !broken ? "" : "The new program doesn't run here";
    }

    std::string settle(const std::string&, bool starts) override
    {
        if (!unsettled.empty())
        {
            return unsettled;
        }

        service = starts ? "starts" : "there";
        return {};
    }

    std::string advice() const override { return advises; }

    std::string logFolder() const override { return logs; }

    void unsettle(const std::string&) override { service.clear(); }

    std::string suggested;
    std::string refuses;
    std::string beside;
    std::string stays;     // why the client doesn't end
    std::string unsettled; // why there is no service
    std::string service;
    std::string advises; // what a person has to do without
    std::string logs;
    bool broken = false;
    bool menu = true;
    std::vector<std::string> done;
};

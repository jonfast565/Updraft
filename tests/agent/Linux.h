// +--------------------------------------------------------------------------------------------------+
// | File:        Linux.h                                                                             |
// | Description: A Linux of files.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/machine_care/AccountSystem.h"
#include "updraft/machine_care/LinuxAccounts.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace updraft;
using namespace updraft::agent;

// A Linux of files. Its tools change those files the way the real ones do.
struct Linux
{
    using Op = fleet::AccountChange::Op;
    using Outcome = base::Process::Outcome;

    static Outcome printed(std::string text, int exitCode = 0)
    {
        Outcome outcome;
        outcome.started = true;
        outcome.exitCode = exitCode;
        outcome.output = std::move(text);

        return outcome;
    }

    test::TempDir dir;
    std::vector<std::string> ran;
    bool broken = false; // the tools say that all went well and do nothing

    Linux();

    std::string at(const std::string& path) const { return dir.path() + path; }

    void put(const std::string& path, const std::string& text)
    {
        std::filesystem::create_directories(at(path.substr(0, path.rfind('/'))));
        REQUIRE(base::Fs::writeFileAtomic(at(path), text));
    }

    std::string text(const std::string& path) const { return base::Fs::readFile(at(path), 1 << 20).value_or(""); }

    void swap(const std::string& path, const std::string& a, const std::string& b)
    {
        std::string currentText = text(path);
        const auto found = currentText.find(a);

        REQUIRE_MESSAGE(found != std::string::npos, a << " in " << currentText);
        put(path, currentText.replace(found, a.size(), b));
    }

    Outcome run(const std::string& tool, const std::vector<std::string>& args);

    LinuxAccounts system(unsigned own = 0);

    AccountReport read(unsigned own = 0) { return system(own).read(); }

    std::string change(Op op, const std::string& name, unsigned own = 0)
    {
        LinuxAccounts accounts = system(own);
        const auto carryOut = AccountSystem::carryOut(accounts, { op, name });

        return carryOut.outcome + (carryOut.code.empty() ? "" : " " + carryOut.code);
    }
};

// +--------------------------------------------------------------------------------------------------+
// | File:        FakeLinux.h                                                                         |
// | Description: A folder that stands in for / on a Linux machine, and tools that answer from a      |
// |              table.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/machine_facts/PostureFact.h"

#include <map>
#include <set>

using namespace updraft;
using namespace updraft::agent;

// A folder that stands in for / on a Linux machine, and tools that answer from a table.
class FakeLinux
{
    using Outcome = base::Process::Outcome;

public:
    // "on", "3", or "?output" for an unknown with its reason.
    static std::string said(const PostureFact& f)
    {
        if (!f.known())
        {
            return "?" + f.reason;
        }

        return f.value.isNumber() ? std::to_string(f.value.asInt()) : f.value.asString();
    }

public:
    FakeLinux& file(const std::string& path, const std::string& text = {})
    {
        const std::string full = m_dir.filePath(path);

        base::Fs::makeDirs(full.substr(0, full.find_last_of('/')));
        base::Fs::writeFileAtomic(full, text);
        return *this;
    }

    FakeLinux& tool(const std::string& program, const std::string& args, Outcome answer)
    {
        file(program.substr(1));
        m_answers[program + " " + args] = std::move(answer);
        return *this;
    }

    std::map<std::string, std::string> collect();

    std::string fact(const std::string& key) { return collect()[key]; }

    const std::set<std::string>& ran() const { return m_ran; }

    std::string root() const { return m_dir.path(); }

private:
    test::TempDir m_dir;
    std::map<std::string, Outcome> m_answers;
    std::set<std::string> m_ran;
};

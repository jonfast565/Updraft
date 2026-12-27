// +--------------------------------------------------------------------------------------------------+
// | File:        LegacyPackagesMachine.h                                                             |
// | Description: A pretend old machine whose every file change counts towards a power cut, and which |
// |              may not rename across drives.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeComputer.h"
#include "FakeMachine.h"

using namespace updraft;

class LegacyPackagesMachine : public test::FakeMachine
{
public:
    explicit LegacyPackagesMachine(FakeComputer& c)
    {
        ground = &c;
        m_c = &c;
    }

    std::unique_ptr<legacy::Stream> open(const std::string& p, bool write) override
    {
        if (write)
        {
            m_c->change();
        }

        return test::FakeMachine::open(p, write);
    }

    bool remove(const std::string& p) override
    {
        if (base::Fs::existsAny(p))
        {
            m_c->change();
        }

        return test::FakeMachine::remove(p);
    }

    bool rename(const std::string& a, const std::string& b) override
    {
        m_c->change();
        return (moves || b.find("/undo/u") != std::string::npos || a.ends_with(".t") ||
                b.find("/state.") != std::string::npos) &&
               test::FakeMachine::rename(a, b);
    }

    bool moves = true; // false: a drive of its own, where nothing can be renamed across
private:
    FakeComputer* m_c;
};

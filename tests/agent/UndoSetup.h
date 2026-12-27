// +--------------------------------------------------------------------------------------------------+
// | File:        UndoSetup.h                                                                         |
// | Description: Going back to the version installed just before is allowed without that version's   |
// |              consent, but only then.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fixture.h"
#include "support/Wait.h"
#include "updraft/agent/AgentEngine.h"

#include <cstdio>
#include <string>

// Test helpers outside the test class (moc). Failures are reported by leaving UndoSetup::ok false.
#define UVERIFY(c) do { if (!(c)) { std::fprintf(stderr, "undoSetup: %s failed: %s\n", #c, u.err.c_str()); return; } } while (0)

#define UCOMPARE(a, b) UVERIFY((a) == (b))
#define UTRY(c, ms) do { (void)::updraft::test::Wait::until([&] { return bool(c); }, ms); UVERIFY(c); } while (0)

// Going back to the version installed just before is allowed without that version's consent, but only then.
struct UndoSetup
{
    Fixture fixture;
    std::unique_ptr<AgentEngine> engine;
    std::string err;
    bool ok = false;
};

#pragma once

namespace updraft::test {

// Where a suite crashed. doctest names the test case only; on Windows this adds the crashing thread's stack to stderr
// (elsewhere the system's crash reports and the sanitizer builds say it).
class CrashTrace {
public:
    static void install();
};

} // namespace updraft::test

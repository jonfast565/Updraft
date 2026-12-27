// +--------------------------------------------------------------------------------------------------+
// | File:        CorpusRecorder.h                                                                    |
// | Description: Test aid, built only with -DUPDRAFT_UDS_CORPUS_RECORD=ON: when UPDRAFT_UDS_CORPUS   |
// |              names a folder, every compile writes its inputs (source, options, the include and   |
// |              payload trees, what a custom reader returned) and its output there, so              |
// |              tests/uds/tst_uds_corpus can replay them against a later compiler.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

// Test aid, built only with -DUPDRAFT_UDS_CORPUS_RECORD=ON: when UPDRAFT_UDS_CORPUS names a folder, every compile
// writes its inputs (source, options, the include and payload trees, what a custom reader returned) and its output
// there, so tests/uds/tst_uds_corpus can replay them against a later compiler. Inactive otherwise.
class CorpusRecorder
{
public:
    struct Compile
    {
        std::string name;
        std::string source;
        std::string target;
        std::string includeRoot;
        std::string payloadDir;
        std::map<std::string, std::string> defines;
        bool customReader = false;
        std::map<std::string, std::optional<std::string>> reads; // what the custom reader returned, by path
        std::vector<std::string> diagnostics;
        std::optional<std::string> programJson; // compact
    };

    static bool active();
    static void record(const Compile& c);
};

} // namespace updraft::uds

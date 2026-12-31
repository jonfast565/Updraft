// +--------------------------------------------------------------------------------------------------+
// | File:        AnswerFile.h                                                                        |
// | Description: A text file with all the answers something gives to a table of questions, one to a  |
// |              line, kept in the repository.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Env.h"
#include "Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace updraft::test
{

// A text file with all the answers something gives to a table of questions, one to a line, kept in the repository.
// After a change on purpose, run the suite with UPDRAFT_ANSWERS_PACK=1 and read the difference before it is committed.
class AnswerFile
{
public:
    static void compare(const std::string& file, const std::string& now)
    {
        if (!Env::get("UPDRAFT_ANSWERS_PACK").empty())
        {
            REQUIRE(base::Fs::writeFileAtomic(file, now, base::Fs::Access::KeepOrShared));
        }

        const auto kept = base::Fs::readFile(file, 16 << 20);

        REQUIRE_MESSAGE(kept, file);

        const std::vector<std::string> want = base::Text::split(base::Text::replaceAll(*kept, "\r\n", "\n"), '\n');
        const std::vector<std::string> have = base::Text::split(now, '\n');

        for (std::size_t i = 0; i < std::min(want.size(), have.size()); ++i)
        {
            const std::string where = "line " + std::to_string(i + 1) + " was: " + want[i] + "\n is: " + have[i];

            REQUIRE_MESSAGE(want[i] == have[i], where);
        }

        UPDRAFT_COMPARE(have.size(), want.size());
    }
};

} // namespace updraft::test

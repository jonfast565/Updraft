// +--------------------------------------------------------------------------------------------------+
// | File:        Packer.h                                                                            |
// | Description: Turns a raw recording into a committed record: the folders become @INC@ / @PAY@     |
// |              everywhere, and a record that still names this machine's home or temp folders       |
// |              (directly or in a file it uses) is left out.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "updraft/base/Json.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::test::corpus;

// Turns a raw recording into a committed record: the folders become @INC@ / @PAY@ everywhere, and a record that still
// names this machine's home or temp folders (directly or in a file it uses) is left out.
class Packer
{
public:
    static base::Json tokenize(const base::Json& r);

    static bool isPrivate(std::string_view text);

    // The files a record uses, read from the recording; false when one is missing or private.
    static bool blobsOf(const base::Json& r, const std::string& raw, std::map<std::string, std::string>* out);

private:
    static std::string replaced(std::string s, const std::vector<std::pair<std::string, std::string>>& roots);

    static base::Json walk(const base::Json& j, const std::vector<std::pair<std::string, std::string>>& roots);
};

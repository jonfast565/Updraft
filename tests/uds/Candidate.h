// +--------------------------------------------------------------------------------------------------+
// | File:        Candidate.h                                                                         |
// | Description: A program with the folders of this replay, its key in the recording, and whether it |
// |              may run here.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "Trees.h"
#include "updraft/uds/Program.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

using namespace updraft;
using namespace updraft::test::corpus;

// A program with the folders of this replay, its key in the recording, and whether it may run here.
struct Candidate
{
    std::string key;
    std::optional<uds::Program> program;
    std::string payload;
    std::string includeRoot;

    static Candidate of(const base::Json& r, Trees& trees, const Corpus& c);

    static Candidate ofScript(const std::string& source, const std::string& target);
};

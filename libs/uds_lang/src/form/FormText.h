// +--------------------------------------------------------------------------------------------------+
// | File:        FormText.h                                                                          |
// | Description: Fields and requirements as lines of a script, and what is wrong with one before it  |
// |              is written.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/FormSource.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Fields and requirements as lines of a script, and what is wrong with one before it is written.
class FormText
{
public:
    static bool validName(const std::string& s); // of a variable
    static std::string quoted(const std::string& text);
    static bool readsBack(const std::string& line, const std::vector<std::string>& words);

    static std::string fieldText(const std::string& command, const FieldIR& f);
    static std::string checkField(const FieldIR& f); // "" when nothing is wrong

    static std::string requirementText(const std::string& command, const FormSource::Requirement& r);
    static std::string checkRequirement(const FormSource::Requirement& r);

private:
    static std::vector<std::string> wordsOf(const FieldIR& f);
};

} // namespace updraft::uds

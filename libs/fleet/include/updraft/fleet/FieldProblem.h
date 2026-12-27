// +--------------------------------------------------------------------------------------------------+
// | File:        FieldProblem.h                                                                      |
// | Description: What is wrong with one field of an entry a person fills in: the parser refuses with |
// |              it, a form shows it at the field.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::fleet
{

// What is wrong with one field of an entry a person fills in: the parser refuses with it, a form shows it at the field.
struct FieldProblem
{
    std::string field; // as it is written in JSON, such as "spec.cpus"
    std::string text;  // goes on from the field's name: "must be 1 to 16"
};

using FieldProblems = std::vector<FieldProblem>;

} // namespace updraft::fleet

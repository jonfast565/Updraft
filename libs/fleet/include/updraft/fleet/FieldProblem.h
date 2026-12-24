#pragma once
#include <string>
#include <vector>

namespace updraft::fleet {

// What is wrong with one field of an entry a person fills in: the parser refuses with it, a form shows it at the field.
struct FieldProblem {
    std::string field;   // as it is written in JSON, such as "spec.cpus"
    std::string text;    // goes on from the field's name: "must be 1 to 16"
};
using FieldProblems = std::vector<FieldProblem>;

// The values a number may have.
struct FieldRange {
    int least, most;
    bool holds(int n) const { return n >= least && n <= most; }
    std::string text() const { return std::to_string(least) + " to " + std::to_string(most); }
};

} // namespace updraft::fleet

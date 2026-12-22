#pragma once
#include "updraft/results/Report.h"
#include "updraft/results/TextStore.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::results {

// What may differ between two outputs that still count as the same.
struct UPDRAFT_RESULTS_EXPORT IgnoreRules {
    bool blanks = false;                  // white space at the end of lines, and empty lines at the end
    bool names = false;                   // the machine's name (whole, and up to its first dot) and its id
    std::vector<std::string> values;      // "serial=*": the text up to the star, and whatever follows it to the next space
    bool any() const { return blanks || names || !values.empty(); }
    std::string text() const;             // "Ignoring trailing blanks and machine names", "" when nothing is ignored
    static std::vector<std::string> parse(std::string_view list);   // "serial=*, pid *": items by comma
    // One line as it is compared.
    std::string apply(std::string_view line, const Row &row) const;
};

// Machines that came to the same thing.
struct UPDRAFT_RESULTS_EXPORT Group {
    std::vector<std::size_t> rows;        // indexes into Report::rows; the first is the one whose text is shown
    std::string key;                      // the same for the same group in a later report
    std::string label;                    // "38 machines printed the same", "Failed (health), still on 2.0.0"
    bool whole = true;                    // its text is all there was
    bool hasText = false;
};

class UPDRAFT_RESULTS_EXPORT Groups {
public:
    using Cancelled = std::function<bool()>;
    // By identical output, largest first; machines without output follow, by why. `which`: the rows to look at.
    static std::vector<Group> byOutput(const Report &r, const std::vector<std::size_t> &which, const TextStore &texts, const IgnoreRules &ignore = {},
                                       const Cancelled &cancelled = {});
    // By how it ended, the version reached and the reason.
    static std::vector<Group> byOutcome(const Report &r, const std::vector<std::size_t> &which);
    static bool outputFirst(const Report &r);   // scripts and package jobs; the rest by outcome

private:
    static std::string key(const Row &row, const TextStore &texts, const IgnoreRules &ignore);
};

} // namespace updraft::results

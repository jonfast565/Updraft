// +--------------------------------------------------------------------------------------------------+
// | File:        VulnRule.h                                                                          |
// | Description: Writes the compliance rule "no version with a known, fixed vulnerability" for one   |
// |              package or product.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/osv/Export.h"
#include "updraft/osv/Exposure.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::osv
{

// Writes the compliance rule "no version with a known, fixed vulnerability" for one package or product.
class UPDRAFT_OSV_EXPORT VulnRule
{
public:
    struct Subject
    {
        std::string ecosystem; // "Debian:13", "npm"
        std::string package;   // as the records name it: for Debian and Ubuntu the source package
        std::string name;      // as the agent reports it: the installed package, or the product
        bool product = false;
        std::string group; // only machines of this host group; empty = all
        bool withUnfixed = false;
    };

    struct Result
    {
        std::string text;    // rule language, with a comment that names the records; empty when there is no rule
        std::string problem; // why there is none
        std::string note;    // what the rule does not cover, for the person who asked

        bool ok() const { return problem.empty(); }
    };

    // What os.version starts with on that release; nullopt for an ecosystem no package manager here installs from.
    static std::optional<std::string> systemOf(const std::string& ecosystem);
    // The order of the ecosystem's versions: dpkg's, rpm's, or semantic versions for a product.
    static std::optional<Exposure::Order> orderFor(const Subject& s);
    static std::string idFor(const Subject& s);
    static Result make(const Subject& s, const std::vector<Record>& records);

private:
    static std::optional<int> semantic(const std::string& a, const std::string& b);

    static std::string condition(const Subject& s, const std::vector<Exposure::Span>& safe);
    static std::string commentOn(const Subject& s, const Exposure& exposure, const std::string& subject,
                                 std::string* note);
    static std::string rule(const Subject& s, const std::vector<Exposure::Span>& safe);
    static std::string listOf(const std::vector<std::string>& ids);
};

} // namespace updraft::osv

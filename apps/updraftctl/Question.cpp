#include "Question.h"

#include "updraft/base/Text.h"
#include "updraft/model/SignerLabel.h"

#include <iostream>

using updraft::SignerLabel;
using updraft::base::Text;

bool Question::yes(const std::string &question)
{
    std::cout << question << " Type yes to go on: " << std::flush;
    std::string answer;
    return std::getline(std::cin, answer) && Text::lower(Text::trimmed(answer)) == "yes";
}

std::string Question::unverified(const std::string &what, const std::string &bad, const std::string &text, bool sure)
{
    // Each line is marked and shown with everything in it, so that none can pass for a line of this program's own.
    std::cout << "The " << what << " does not verify: " << SignerLabel::revealed(bad) << "\nAnybody could have written what it says:\n";
    for (const std::string &line : Text::split(text, '\n')) std::cout << "  | " << SignerLabel::revealed(line) << "\n";
    return sure || yes("Approve all of it, as shown?") ? std::string() : "not approved";
}

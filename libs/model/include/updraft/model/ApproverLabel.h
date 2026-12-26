#pragma once
#include "updraft/model/Export.h"

#include <string>
#include <string_view>

namespace updraft {

// The label of an account: one line a person can trust the look of.
class UPDRAFT_MODEL_EXPORT ApproverLabel {
public:
    static constexpr std::size_t kMaxLength = 60;   // UTF-16 units
    static bool valid(std::string_view label);
    // Two labels with the same folded form look alike: case, composition and the width or number of spaces are ignored.
    static std::string folded(std::string_view label);
    // Text from elsewhere made safe to read before signing: control, bidirectional and invisible characters become
    // "<U+202E>". Line breaks and tabs stay.
    static std::string revealed(std::string_view text);

private:
    static bool misleading(char32_t c);
};

} // namespace updraft

// +--------------------------------------------------------------------------------------------------+
// | File:        SealedLetter.h                                                                      |
// | Description: Something that only some people and machines can read, each named by the Ed25519    |
// |              key of its certificate (or, on old systems, the plain key): a script, its output,   |
// |              collected files.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// Something that only some people and machines can read, each named by the Ed25519 key of its certificate (or, on old
// systems, the plain key): a script, its output, collected files. Whoever passes it on can read nothing and change
// nothing. It does not say who wrote it: what matters is signed inside or outside.
//
//   "L1", how many readers (2 bytes), a one-time public key (32), for each reader a tag (4) and the text's key for them
//   (72), the text
//
// `about` says what it belongs to. It is not in the letter and must be the same to open it, so a letter can't be passed
// off as another one.
class UPDRAFT_MODEL_EXPORT SealedLetter
{
public:
    static constexpr std::size_t kMaxReaders = 320;
    static constexpr std::size_t kSeedBytes = 32;
    static constexpr std::size_t kSlotBytes = 4 + 72;
    static constexpr std::size_t kHeadBytes = 2 + 2 + 32;
    static constexpr std::size_t kTextMore = 40;

    static constexpr std::size_t overhead(std::size_t readers) { return kHeadBytes + readers * kSlotBytes + kTextMore; }

    // `seed`: kSeedBytes that nobody can guess and no other letter had: random ones, or seedFor(). "" when a key is not
    // whole.
    static std::string seal(const std::vector<std::string>& readers, std::string_view about, std::string_view text,
                            std::string_view seed);
    // For systems without random numbers: from this one's secret key. Only the same text about the same thing gives the
    // same seed.
    static std::string seedFor(std::string_view mySecret, std::string_view about, std::string_view text);
    // Where one comes from: random, or worked out with this secret key. Whoever seals has to say which.
    using Seed = std::function<std::string(std::string_view about, std::string_view text)>;
    static Seed random();
    static Seed workedOut(std::string mySecret);

    struct Opened
    {
        std::optional<std::string> text;
        bool mine = false; // it names this key; without a text it was changed, or belongs to something else
    };

    static Opened open(std::string_view mySecret, std::string_view about, std::string_view letter);
    static std::size_t readers(std::string_view letter); // how many it names; 0 when it is no letter

private:
    static std::string textKey(std::string_view key, std::string_view about);

    static std::string tag(std::string_view oneTime, std::string_view reader);
    static std::string slotKey(std::string_view shared, std::string_view oneTime, std::string_view reader);
};

} // namespace updraft

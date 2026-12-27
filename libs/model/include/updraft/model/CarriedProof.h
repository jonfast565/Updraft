// +--------------------------------------------------------------------------------------------------+
// | File:        CarriedProof.h                                                                      |
// | Description: A signed text that brings along the trust file its signer is in, for whoever knows  |
// |              only the root certificate and has no fleet server to ask: a setup program, years    |
// |              later perhaps, on a computer that belongs to no fleet.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// A signed text that brings along the trust file its signer is in, for whoever knows only the root certificate and has
// no fleet server to ask: a setup program, years later perhaps, on a computer that belongs to no fleet.
//
//   {"format": 1, "signed": "<time>", "text": "...", "signatures": [...], "trust": "<trust.json>", "trust_signature":
//   "<its .sig file>"[, "roots": "<roots.json>"]}
//
// The signature is over the time, a line feed and the text. The signer has to have been allowed to sign it at that
// time. What was decided later, such as ending an account whose key was stolen, can't be known from it.
class UPDRAFT_MODEL_EXPORT CarriedProof
{
public:
    static constexpr std::size_t kMaxBytes = 6 * 1024 * 1024; // two trust files' worth, and what quoting adds

    struct Files
    {
        std::string trust;
        std::string signature;
        std::string roots;
    }; // as they are published; roots: "" while there was only one root

    // the signer's account id
    std::string text;
    std::string signer;
    base::TimePoint at{};

    // "" when `secretKey` is not a whole key.
    static std::string make(DocumentKind kind, std::string_view text, std::string_view secretKey, const Files& files,
                            base::TimePoint now = base::Time::now());
    // Signed by an account that may do that on every machine. `rootKey`: 32 raw bytes.
    static std::optional<CarriedProof> check(DocumentKind kind, std::string_view right, std::string_view proof,
                                             std::string_view rootKey, std::string* why);
    // The text in it without checking anything, or all of it when it is no such proof: for whoever knows no root.
    static std::string textOf(std::string_view proof);

private:
    static std::string signedText(std::string_view at, std::string_view text);
    static std::optional<CarriedProof> no(std::string* why, std::string reason);
};

} // namespace updraft

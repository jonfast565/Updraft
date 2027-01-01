// +--------------------------------------------------------------------------------------------------+
// | File:        CommandReview.h                                                                     |
// | Description: What a second person sees and signs.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet
{

// What a second person sees and signs. Everything here comes from the payload bytes the first person signed, held in
// memory and signed as they are: nothing is taken from the server's own description of the command.
class UPDRAFT_FLEET_EXPORT CommandReview
{
public:
    enum class First
    {
        Verified,
        Unknown,
        BadSignature
    }; // what is known about the first signature

    struct Fact
    {
        std::string name;
        std::string value;
    };

    struct Approval
    {
        std::string body;  // for POST /admin/pending/<id>/cosign
        std::string error; // why it was not signed, when body is empty
    };

    // nullopt (and *why) when the bytes are not a command waiting for a second signature.
    static std::optional<CommandReview> open(std::string_view envelope, const Trust& trust, base::TimePoint now,
                                             std::string* why);
    // Every readable command in the answer of GET /admin/pending, oldest first; *unreadable counts the others.
    static std::vector<CommandReview> openAll(const base::Json& answer, const Trust& trust, base::TimePoint now,
                                              int* unreadable);

    const Command& command() const { return m_command; }

    First first() const { return m_first; }

    const Approver& firstApprover() const { return m_approver; }

    std::string firstText()
        const; // "Alex from IT", "unknown key 0123456789abcdef: signed by a key this machine does not trust", ...

    // A script is encrypted for whoever may sign it: shown and approved only after it was opened
    // (sealed_script::ScriptSealer::open).
    bool scriptUnread() const { return !m_command.sealed().empty() && !m_opened; }

    void setScript(Script script);
    void setFileJob(FileJob job); // the same for a file operation

    // The whole command, field by field, and its long texts in full (a script's body, answer files). Characters that
    // could mislead are shown as "<U+202E>".
    std::vector<Fact> facts() const;
    std::vector<Fact> texts() const;
    static std::string targetsText(const Command& c);
    // The same for a command nobody has signed (CommandDraft).
    static std::vector<Fact> factsOf(const Command& c);
    static std::vector<Fact> textsOf(const Command& c);

    // Why nobody should sign it ("" = it may be approved): expired, the first signature is not that of an account, that
    // account may not sign this action, or the bytes hold something the facts above do not show.
    std::string problem(base::TimePoint now) const;
    Approval approve(std::string_view secretKey, base::TimePoint now) const;

    // The ids of older waiting commands of the same account that some of the same machines would refuse once this one
    // has run there: its serials only go up, so approve the oldest first.
    std::vector<std::string> overtakes(const std::vector<CommandReview>& waiting) const;

private:
    static bool refuse(std::string* why, const std::string& message);
    static bool isHeader(const std::string& path);

    CommandReview() = default;
    static std::vector<Fact> content(const Command& c, const base::Json& payload);
    static std::vector<Fact> longTexts(const base::Json& payload);
    static bool mayOverlap(const Command& a, const Command& b);

    std::string m_payload;
    base::Json m_json; // the payload, for showing all of it; with the script once it is opened
    bool m_opened = false;
    Command m_command;
    First m_first = First::Unknown;
    std::string m_doubt; // why the first signature does not count
    Approver m_approver;
    Trust m_trust;
};

} // namespace updraft::fleet

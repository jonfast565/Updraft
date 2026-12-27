#pragma once
#include "updraft/base/Json.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/MachineKey.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::certs
{

// A person's word that a key is a certain machine's, and what that machine is called (right `enrol`). It carries that person's certificate, so it goes on counting when the
// certificate has ended: the root issued it, and it was good on the day. It ends when the account may not vouch any more.
//
//   {"format": 1, "statement": "<base64 of {"machine", "key", "name", "made"}>", "certificate": "<base64 DER>", "signatures": [...]}      (kind `vouch`)
class UPDRAFT_CERTS_EXPORT MachineVouch
{
public:
    static constexpr std::size_t kMaxBytes = 8192;

    // `key`: the machine's, 32 raw bytes. `name`: a MachineName::plain, "" = it told none. "" when `secretKey` is not that certificate's.
    static std::string make(const std::string& machine, std::string_view key, const std::string& name,
                            const Certificate& mine, std::string_view secretKey, base::TimePoint now);
    static std::optional<MachineVouch> parse(std::string_view text, std::string* why);

    const std::string& machine() const { return m_machine; }

    const std::string& key() const { return m_key; }

    const std::string& name() const { return m_name; }

    const std::string& by() const { return m_certificate.name(); } // the account's id

    // Why it does not count, "" = it does. `roots`: every root this fleet has had.
    std::string problem(const Trust& trust, const std::vector<Certificate>& roots) const;

private:
    explicit MachineVouch(Certificate c)
        : m_certificate(std::move(c))
    {}

    Certificate m_certificate;
    std::string m_statement, m_machine, m_key, m_name;
    base::TimePoint m_made{};
};

// One machine of the server's list, and what a console may believe about it. The server's own word counts for nothing here.
class UPDRAFT_CERTS_EXPORT EnrolledMachine
{
public:
    enum class Standing
    {
        Vouched, // by somebody who may
        Fits,    // it joined with a code of the person asking: they can vouch without looking further
        Open,    // nobody has yet: another one made the code, or the fingerprint has to be compared
        Broken,  // its key does not follow from the one somebody vouched for
    };
    // `mine`: the secret keys of the person asking, old ones too. nullopt for an entry that makes no sense.
    static std::optional<EnrolledMachine> read(const base::Json& entry, const Trust& trust,
                                               const std::vector<Certificate>& roots,
                                               const std::vector<std::string>& mine);

    std::string machine, key, access, by, byName,
        enrolled; // key: 32 raw bytes; by: the account that vouched, byName: as people call it; access: open, shut, copied, again
    std::string name; // what it was called when somebody vouched for it, "" = nothing
    std::vector<std::string>
        keys;          // `key` and those before it, for what it signed earlier; empty when it can't be believed
    std::string note;  // why an earlier vouch does not count any more
    std::string asked; // when another key wanted to join as this machine, "" = never
    Standing standing = Standing::Open;

    bool believed() const
    {
        return standing == Standing::Vouched || standing == Standing::Fits;
    } // this key is this machine's

    // Whether a person said that this is its name. `reported`: MachineName::reported; without a name it is shown by its id, which needs nobody's word.
    bool called(const std::string& reported) const
    {
        return reported.empty() || (standing == Standing::Vouched && name == reported);
    }
};

} // namespace updraft::certs

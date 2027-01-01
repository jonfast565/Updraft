#include "FileQueueVerb.h"

#include "SealedCommand.h"
#include "updraft/base/Crypto.h"
#include "updraft/files/CodeWords.h"
#include "updraft/files/FileBook.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/SealedLetter.h"

#include <iostream>

using updraft::ApproverLabel;
using updraft::base::Json;
using updraft::files::FileBook;
using updraft::files::Listed;
using updraft::fleet::MachineLetter;

namespace
{

constexpr std::size_t kMaxLetter = 256 * 1024;

} // namespace

int FileQueueVerb::run() const
{
    const auto machines = m_p.values("machine");

    if (machines.size() != 1)
    {
        std::cerr << "error: file-queue needs one --machine ID\n";
        return kUsage;
    }

    std::string why;
    const auto told = m_admin.call("GET", "/admin/files/queue/" + machines[0], {}, &why);

    if (!told)
    {
        return fail(why);
    }

    if ((*told)["sealed"].asString().empty())
    {
        std::cout << "the machine has said nothing of operations with files\n";
        return kOk;
    }

    const auto queue = opened(machines[0], *told, &why);

    if (!queue)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*queue);
        return kOk;
    }

    std::cout << "as of " << (*told)["received"].asString() << "\n";

    for (const Json& row : (*queue)["operations"].array())
    {
        if (const auto one = Listed::read(row))
        {
            print(*one);
        }
    }

    std::cout << "remove one: updraftctl fleet push --server " << m_p.value("server") << " --machine " << machines[0]
              << " --action job --op stop --operation NUMBER\n";
    return kOk;
}

std::optional<Json> FileQueueVerb::opened(const std::string& machine, const Json& told, std::string* why) const
{
    const auto keys = updraft::keys::ApprovalKey::opening(m_p.value("key"), why);
    const auto proofs = SealedCommand::machineKeys(m_p, m_p.value("server"), machine);
    const std::string letter = updraft::base::Crypto::fromBase64Up(told["sealed"].asString(), kMaxLetter).value_or("");

    if (proofs.empty())
    {
        *why = "nobody has vouched for this machine, so it can't be told whether this is its queue";
    }

    for (const std::string& proof : proofs)
    {
        for (const std::string& key : keys)
        {
            const auto with = [&key](std::string_view a, std::string_view l)
            {
                return updraft::SealedLetter::open(key, a, l);
            };

            if (const auto text = MachineLetter::open(MachineLetter::aboutQueue(machine), letter, with, proof, why))
            {
                return Json::parse(*text);
            }
        }
    }

    return std::nullopt;
}

// The names are the machine's, and a terminal must not act on them.
void FileQueueVerb::print(const Listed& one)
{
    const int far = one.thousandths();

    std::cout << padded(std::to_string(one.number), 6) << padded(FileBook::name(one.state), 9)
              << padded(one.over() || far < 0 ? "" : std::to_string(far / 10) + " %", 6)
              << padded(updraft::files::Operation::name(one.kind), 12) << ApproverLabel::revealed(one.path);

    if (one.paths > 1)
    {
        std::cout << " and " << one.paths - 1 << " more";
    }

    if (!one.to.empty())
    {
        std::cout << " -> " << ApproverLabel::revealed(one.to);
    }

    std::cout << "  for " << ApproverLabel::revealed(one.by);

    if (!one.command.empty())
    {
        std::cout << " (" << ApproverLabel::revealed(one.command) << ")";
    }

    std::cout << "\n";

    if (const std::string words = updraft::files::CodeWords::of(one.code); !words.empty())
    {
        std::cout << "      " << words << "\n";
    }
}

#include "updraft/model/SealedFiles.h"

#include "OutputCheck.h"
#include "updraft/base/Crypto.h"
#include "updraft/model/SealedOutput.h"

namespace updraft
{

using base::Crypto;

std::string SealedFiles::about(std::string_view command, std::string_view machine)
{
    return "files\n" + std::string(command) + "\n" + std::string(machine) + "\n";
}

std::string SealedFiles::seal(std::string_view command, std::string_view machine, std::string_view archive,
                              const std::vector<std::string>& readers, const SealedOutput::Sign& sign,
                              const SealedLetter::Seed& seed)
{
    const std::string where = about(command, machine);
    const std::string signature = sign(where + Crypto::sha256(archive));

    if (signature.size() != Crypto::kSignatureBytes)
    {
        return {};
    }

    const std::string text = signature + std::string(archive);

    return SealedLetter::seal(readers, where, text, seed(where, text));
}

std::optional<SealedFiles::Opened> SealedFiles::open(std::string_view command, std::string_view machine,
                                                     std::string_view sealed, std::string_view mySecret)
{
    const std::string where = about(command, machine);
    const auto opened = SealedLetter::open(mySecret, where, sealed);

    if (!opened.text || opened.text->size() <= Crypto::kSignatureBytes)
    {
        return std::nullopt;
    }

    Opened out
    {
        opened.text->substr(Crypto::kSignatureBytes),
        opened.text->substr(0, Crypto::kSignatureBytes),
        {}
    };

    out.signedText = where + Crypto::sha256(out.archive);
    return out;
}

bool SealedFiles::Opened::from(const std::vector<std::string>& machineKeys) const
{
    return OutputCheck::byOneOf(machineKeys, signature, signedText);
}

} // namespace updraft

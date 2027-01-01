#include "updraft/fleet/MachineLetter.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"

namespace updraft::fleet
{

using base::Crypto;

std::string MachineLetter::aboutParcel(const std::string& command, const std::string& machine)
{
    return "file-parcel\n" + command + "\n" + machine;
}

std::string MachineLetter::aboutQueue(const std::string& machine)
{
    return "file-queue\n" + machine;
}

std::string MachineLetter::signedText(const std::string& about, std::string_view text)
{
    return std::to_string(about.size()) + "\n" + about + std::string(text);
}

std::string MachineLetter::make(const std::string& about, std::string_view text,
                                const std::vector<std::string>& readers, const Sign& sign,
                                const SealedLetter::Seed& seed)
{
    const std::string signature = sign(signedText(about, text));

    if (signature.size() != Crypto::kSignatureBytes || readers.empty())
    {
        return {};
    }

    const std::string content = signature + std::string(text);

    return SealedLetter::seal(readers, about, content, seed(about, content));
}

std::optional<std::string> MachineLetter::open(const std::string& about, std::string_view letter,
                                               const SealedScript::Open& with, std::string_view machineKey,
                                               std::string* why)
{
    const auto fail = [why](const char* text)
    {
        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    const auto opened = with(about, letter);

    if (!opened.text)
    {
        return fail(opened.mine ? "it was changed on its way" : "it is encrypted for somebody else");
    }

    if (opened.text->size() < Crypto::kSignatureBytes)
    {
        return fail("it is no letter of a machine");
    }

    const std::string signature = opened.text->substr(0, Crypto::kSignatureBytes);
    std::string text = opened.text->substr(Crypto::kSignatureBytes);

    if (!Signature{ KeyFingerprint::of(machineKey), signature }.verify(DocumentKind::Files, signedText(about, text),
                                                                       machineKey))
    {
        return fail("it is not from this machine");
    }

    return text;
}

} // namespace updraft::fleet

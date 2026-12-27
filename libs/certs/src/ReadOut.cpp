#include "updraft/certs/ReadOut.h"

#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::certs
{

ReadOut::Says ReadOut::compare(std::string_view typed, std::string_view fingerprint)
{
    std::string text;

    for (const char c : typed)
    {
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
        {
            text += c >= 'A' && c <= 'F' ? char(c - 'A' + 'a') : c;
        }
    }

    if (text.empty())
    {
        return Says::Nothing;
    }

    if (!std::all_of(text.begin(), text.end(),
                     [](char c)
                     {
                         return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                     }))
    {
        return Says::NoDigits;
    }

    if (text.size() < kLeast)
    {
        return Says::TooShort;
    }

    if (text.size() > KeyFingerprint::kLength)
    {
        return Says::TooLong;
    }

    return KeyFingerprint::valid(fingerprint) && fingerprint.starts_with(text) ? Says::Same : Says::Other;
}

std::string ReadOut::problem(Says says)
{
    switch (says)
    {
    case Says::Same:
        return {};
    case Says::NoDigits:
        return "A fingerprint has only 0 to 9 and a to f.";
    case Says::TooLong:
        return "A fingerprint has " + std::to_string(KeyFingerprint::kLength) + " characters.";
    case Says::Other:
        return "That is not the key that waits here. Somebody may have swapped it.";
    case Says::Nothing:
    case Says::TooShort:
        break;
    }

    return "Type at least the first " + std::to_string(kLeast) +
           " characters of the fingerprint, as read out by whoever made the key.";
}

bool ReadOut::needed(Renewal::State state)
{
    return state != Renewal::State::Ready && state != Renewal::State::Alone && state != Renewal::State::Granted;
}

std::string ReadOut::tail(std::string_view fingerprint)
{
    return std::string(fingerprint.substr(fingerprint.size() - std::min<std::size_t>(fingerprint.size(), 6)));
}

} // namespace updraft::certs

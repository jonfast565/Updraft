#include "updraft/model/SealedOutput.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;

namespace
{

struct Mark
{
    char c;
    const char* name;
};

constexpr Mark kMarks[] =
{
    {
        'o',
        "out"
    },
    {
        'e',
        "err"
    },
    {
        'z',
        SealedOutput::kEnd
    }
};
constexpr std::size_t kMaxPiece = 64 * 1024;

bool byOneOf(const std::vector<std::string>& keys, const std::string& signature, const std::string& text)
{
    return std::any_of(keys.begin(), keys.end(),
                       [&](const std::string& k)
                       {
                           return Signature{ KeyFingerprint::of(k), signature }.verify(DocumentKind::Output, text, k);
                       });
}

}

std::string SealedOutput::about(const Place& at)
{
    std::string s = "output\n";

    for (const std::string& part : { at.command, at.machine })
    { // both are at most 64 characters
        s += char(part.size());
        s += part;
    }

    for (int shift = 56; shift >= 0; shift -= 8)
    {
        s += char((std::uint64_t(at.seq) >> shift) & 0xFF);
    }

    return s;
}

std::string SealedOutput::seal(const Place& at, std::string_view stream, std::string_view data,
                               const std::vector<std::string>& readers, const Sign& sign,
                               const SealedLetter::Seed& seed)
{
    std::string content; // the stream's mark and the text

    for (const Mark& m : kMarks)
    {
        if (stream == m.name)
        {
            content = m.c;
        }
    }

    if (content.empty())
    {
        return {};
    }

    content.append(data);
    const std::string where = about(at), signature = sign(where + content);

    if (signature.size() != Crypto::kSignatureBytes)
    {
        return {};
    }

    const std::string text = signature + content, letter = SealedLetter::seal(readers, where, text, seed(where, text));
    return letter.empty() ? letter : Crypto::toBase64(letter);
}

std::optional<SealedOutput::Piece> SealedOutput::open(const Place& at, std::string_view base64,
                                                      std::string_view mySecret, bool* mine)
{
    const auto letter = Crypto::fromBase64Up(base64, kMaxPiece);
    const std::string where = about(at);
    const auto o = letter ? SealedLetter::open(mySecret, where, *letter) : SealedLetter::Opened();

    if (mine)
    {
        *mine = o.mine;
    }

    if (!o.text || o.text->size() <= Crypto::kSignatureBytes)
    {
        return std::nullopt;
    }

    const std::string content = o.text->substr(Crypto::kSignatureBytes);

    Piece p
    {
        {},
        content.substr(1),
        o.text->substr(0, Crypto::kSignatureBytes),
        where + content
    };

    for (const Mark& m : kMarks)
    {
        if (content[0] == m.c)
        {
            p.stream = m.name;
        }
    }

    if (p.stream.empty())
    {
        return std::nullopt;
    }

    return p;
}

bool SealedOutput::Piece::from(const std::vector<std::string>& machineKeys) const
{
    return byOneOf(machineKeys, signature, signedText);
}

std::string SealedFiles::about(std::string_view command, std::string_view machine)
{
    return "files\n" + std::string(command) + "\n" + std::string(machine) + "\n";
}

std::string SealedFiles::seal(std::string_view command, std::string_view machine, std::string_view archive,
                              const std::vector<std::string>& readers, const SealedOutput::Sign& sign,
                              const SealedLetter::Seed& seed)
{
    const std::string where = about(command, machine), signature = sign(where + Crypto::sha256(archive));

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
    const auto o = SealedLetter::open(mySecret, where, sealed);

    if (!o.text || o.text->size() <= Crypto::kSignatureBytes)
    {
        return std::nullopt;
    }

    Opened out
    {
        o.text->substr(Crypto::kSignatureBytes),
        o.text->substr(0, Crypto::kSignatureBytes),
        {}
    };

    out.signedText = where + Crypto::sha256(out.archive);
    return out;
}

bool SealedFiles::Opened::from(const std::vector<std::string>& machineKeys) const
{
    return byOneOf(machineKeys, signature, signedText);
}

} // namespace updraft

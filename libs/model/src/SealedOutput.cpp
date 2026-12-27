#include "updraft/model/SealedOutput.h"

#include "Mark.h"
#include "OutputCheck.h"
#include "updraft/base/Crypto.h"

namespace updraft
{

using base::Crypto;

namespace
{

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

}

std::string SealedOutput::about(const Place& at)
{
    std::string s = "output\n";

    for (const std::string& part : { at.command, at.machine })
    {
        // both are at most 64 characters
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
    const std::string where = about(at);
    const std::string signature = sign(where + content);

    if (signature.size() != Crypto::kSignatureBytes)
    {
        return {};
    }

    const std::string text = signature + content;
    const std::string letter = SealedLetter::seal(readers, where, text, seed(where, text));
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
    return OutputCheck::byOneOf(machineKeys, signature, signedText);
}

} // namespace updraft

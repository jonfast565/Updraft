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
    std::string text = "output\n";

    for (const std::string& part : { at.command, at.machine })
    {
        // both are at most 64 characters
        text += char(part.size());
        text += part;
    }

    for (int shift = 56; shift >= 0; shift -= 8)
    {
        text += char((std::uint64_t(at.seq) >> shift) & 0xFF);
    }

    return text;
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
    const auto opened = letter ? SealedLetter::open(mySecret, where, *letter) : SealedLetter::Opened();

    if (mine)
    {
        *mine = opened.mine;
    }

    if (!opened.text || opened.text->size() <= Crypto::kSignatureBytes)
    {
        return std::nullopt;
    }

    const std::string content = opened.text->substr(Crypto::kSignatureBytes);

    Piece piece
    {
        {},
        content.substr(1),
        opened.text->substr(0, Crypto::kSignatureBytes),
        where + content
    };

    for (const Mark& m : kMarks)
    {
        if (content[0] == m.c)
        {
            piece.stream = m.name;
        }
    }

    if (piece.stream.empty())
    {
        return std::nullopt;
    }

    return piece;
}

bool SealedOutput::Piece::from(const std::vector<std::string>& machineKeys) const
{
    return OutputCheck::byOneOf(machineKeys, signature, signedText);
}

} // namespace updraft

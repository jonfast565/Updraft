#include "updraft/sealed_script/SealedOutput.h"

#include "updraft/base/Crypto.h"

namespace updraft::sealed_script {

using base::Crypto;
using sealed::SealedBox;

namespace {
struct Mark { char c; const char *name; };
constexpr Mark kMarks[] = {{'o', "out"}, {'e', "err"}, {'z', SealedOutput::kEnd}};
constexpr std::size_t kMaxPiece = 64 * 1024;
}

// `content`: the stream's mark and the text.
std::string SealedOutput::statement(const Place &at, std::string_view content)
{
    std::string s = "updraft-sealed-output-v1\n";
    for (const std::string &part : {at.command, at.machine}) {   // both are at most 64 characters
        s += char(part.size());
        s += part;
    }
    for (int shift = 56; shift >= 0; shift -= 8) s += char((std::uint64_t(at.seq) >> shift) & 0xFF);
    return s.append(content);
}

std::string SealedOutput::seal(const Place &at, std::string_view stream, std::string_view data, const std::string &sealTo, const fleet::MachineKey &machine)
{
    std::string content;
    for (const Mark &m : kMarks) if (stream == m.name) content = m.c;
    if (content.empty()) return {};
    content.append(data);
    const std::string signature = machine.sign(statement(at, content));
    const std::string box = signature.empty() ? std::string() : SealedBox::seal(sealTo, signature + content);
    return box.empty() ? box : Crypto::toBase64(box);
}

std::optional<SealedOutput::Piece> SealedOutput::open(const Place &at, std::string_view base64, const SealedBox::Keys &mine)
{
    const auto box = Crypto::fromBase64Up(base64, kMaxPiece);
    const auto plain = box ? SealedBox::open(mine, *box) : std::nullopt;
    if (!plain || plain->size() <= Crypto::kSignatureBytes) return std::nullopt;
    const std::string content = plain->substr(Crypto::kSignatureBytes);
    Piece p{{}, content.substr(1), plain->substr(0, Crypto::kSignatureBytes), statement(at, content)};
    for (const Mark &m : kMarks) if (content[0] == m.c) p.stream = m.name;
    if (p.stream.empty()) return std::nullopt;
    return p;
}

bool SealedOutput::Piece::from(const std::string &identity) const { return Crypto::verify(signedText, signature, identity); }

} // namespace updraft::sealed_script

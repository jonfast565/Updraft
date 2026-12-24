#include "updraft/fleet/CommandKeys.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>

namespace updraft::fleet {

using base::Crypto;
using base::Json;
using base::Text;

namespace {

bool reject(std::string *why, const std::string &message)
{
    if (why) *why = message;
    return false;
}

// Valid UTF-8 as code points.
std::u32string codePoints(std::string_view utf8)
{
    const std::u16string units = Text::toUtf16(utf8);
    std::u32string out;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const char32_t c = units[i];
        const bool pair = c >= 0xD800 && c < 0xDC00 && i + 1 < units.size();
        out.push_back(pair ? 0x10000 + ((c - 0xD800) << 10) + (char32_t(units[++i]) - 0xDC00) : c);
    }
    return out;
}

std::string utf8Of(char32_t c)
{
    if (c < 0x10000) return Text::fromUtf16(std::u16string(1, char16_t(c)));
    const char16_t pair[] = {char16_t(0xD800 + ((c - 0x10000) >> 10)), char16_t(0xDC00 + ((c - 0x10000) & 0x3FF))};
    return Text::fromUtf16(std::u16string_view(pair, 2));
}

} // namespace

// ---- fingerprints and signers ---------------------------------------------------------------------------------------

std::string KeyFingerprint::of(std::string_view rawPublicKey) { return Crypto::sha256Hex(rawPublicKey); }

bool KeyFingerprint::valid(std::string_view f)
{
    return f.size() == kLength && std::all_of(f.begin(), f.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string KeyFingerprint::shortForm(std::string_view f) { return std::string(f.substr(0, 16)); }

std::string Signer::name() const { return label.empty() ? "key " + KeyFingerprint::shortForm(fingerprint) : label; }

std::string SignedBy::describe() const
{
    if (signers.empty()) return "an unknown signer";   // nothing was verified: never a claim that something was
    if (!listed) return "an administrator of this fleet";
    std::string text = signers.front().name();
    for (std::size_t i = 1; i < signers.size(); ++i) text += (i + 1 == signers.size() ? " and " : ", ") + signers[i].name();
    return text;
}

// ---- labels ---------------------------------------------------------------------------------------------------------

// Characters that show nothing, reorder what is around them, or pass for a space or a line break.
bool SignerLabel::misleading(char32_t c)
{
    struct Range { char32_t from, to; };
    static constexpr Range kRanges[] = {
        {0x0000, 0x001F}, {0x007F, 0x009F}, {0x00AD, 0x00AD}, {0x034F, 0x034F}, {0x061C, 0x061C}, {0x115F, 0x1160}, {0x17B4, 0x17B5},
        {0x180B, 0x180F}, {0x200B, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F}, {0x2800, 0x2800}, {0x3164, 0x3164}, {0xD800, 0xDFFF},
        {0xFE00, 0xFE0F}, {0xFEFF, 0xFEFF}, {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFFB}, {0xFFFE, 0xFFFF}, {0x1BCA0, 0x1BCA3}, {0x1D173, 0x1D17A},
        {0xE0000, 0xE0FFF},
    };
    return std::any_of(std::begin(kRanges), std::end(kRanges), [c](const Range &r) { return c >= r.from && c <= r.to; });
}

bool SignerLabel::valid(std::string_view label)
{
    if (label.empty() || Text::utf16Length(label) > kMaxLength) return false;
    if (Text::sanitizeUtf8(label) != label || Text::trimmedUnicode(label) != label) return false;
    const std::u32string points = codePoints(label);
    return std::none_of(points.begin(), points.end(), [](char32_t c) { return misleading(c) || c == 0xFFFD; });
}

std::string SignerLabel::folded(std::string_view label)
{
    std::string out;
    bool space = false;
    for (const char32_t c : codePoints(Text::lowerUnicode(Text::nfc(label)))) {
        if (Text::isUnicodeSpace(c)) { space = true; continue; }
        if (space && !out.empty()) out += ' ';
        space = false;
        out += utf8Of(c);
    }
    return Text::nfc(out);
}

std::string SignerLabel::revealed(std::string_view text)
{
    std::string out;
    for (const char32_t c : codePoints(Text::sanitizeUtf8(text))) {
        if (c == U'\n' || c == U'\t' || !misleading(c)) { out += utf8Of(c); continue; }
        char code[16];
        std::snprintf(code, sizeof code, "<U+%04X>", unsigned(c));
        out += code;
    }
    return out;
}

// ---- the list -------------------------------------------------------------------------------------------------------

bool CommandKey::allows(CommandAction a) const { return std::find(actions.begin(), actions.end(), a) != actions.end(); }

const CommandKey *CommandKeys::find(std::string_view fingerprint) const
{
    const auto it = std::find_if(m_keys.begin(), m_keys.end(), [&](const CommandKey &k) { return k.fingerprint() == fingerprint; });
    return it == m_keys.end() ? nullptr : &*it;
}

bool CommandKeys::needsCosign(CommandAction a) const { return std::find(m_cosign.begin(), m_cosign.end(), a) != m_cosign.end(); }

Signer CommandKeys::signer(std::string_view fingerprint) const
{
    const CommandKey *k = find(fingerprint);
    return {std::string(fingerprint), k ? k->label : std::string()};
}

CommandKeys CommandKeys::followed(const std::function<std::optional<Line>(const std::string &key)> &lineOf) const
{
    const auto has = [](const std::vector<std::string> &list, const std::string &key) { return std::find(list.begin(), list.end(), key) != list.end(); };
    const auto listed = [&](const std::string &key) { return std::any_of(m_keys.begin(), m_keys.end(), [&](const CommandKey &k) { return k.publicKey == key; }); };
    CommandKeys out;
    out.m_cosign = m_cosign;
    for (const CommandKey &k : m_keys) {
        const auto line = lineOf(k.publicKey);
        if (!line) { out.m_keys.push_back(k); continue; }
        CommandKey next = k;
        next.holder = line->first;
        // from this key to the next one the owner lists, which has rights of its own
        auto at = std::find(line->known.begin(), line->known.end(), k.publicKey);
        while (at != line->known.end()) {
            next.publicKey = *at;
            if (has(line->valid, *at)) out.m_keys.push_back(next);
            if (++at != line->known.end() && listed(*at)) break;
        }
    }
    return out;
}

CommandKeys CommandKeys::onePerHolder(const std::vector<Signer> &signers) const
{
    CommandKeys out;
    out.m_cosign = m_cosign;
    const auto signedIt = [&](const CommandKey &k) { return std::any_of(signers.begin(), signers.end(), [&](const Signer &s) { return s.fingerprint == k.fingerprint(); }); };
    for (const CommandKey &k : m_keys) {
        const auto same = std::find_if(out.m_keys.begin(), out.m_keys.end(), [&](const CommandKey &o) { return o.who() == k.who(); });
        if (same == out.m_keys.end()) out.m_keys.push_back(k);
        else if (signedIt(k) && !signedIt(*same)) *same = k;
    }
    return out;
}

std::string CommandKeys::signingProblem(CommandAction action, std::string_view fingerprint, bool cosign) const
{
    const std::string name = CommandCodec::actionName(action);
    const CommandKey *mine = find(fingerprint);
    if (!mine) return "Your key is not in the keys file: machines with that list would refuse the command.";
    if (!mine->allows(action)) return mine->signerName() + " may not sign " + name + ": machines would refuse it.";
    if (!cosign) return needsCosign(action) ? name + " needs two signatures." : std::string();
    const bool another = std::any_of(m_keys.begin(), m_keys.end(), [&](const CommandKey &k) { return k.who() != mine->who() && k.allows(action); });
    return another ? std::string() : "Nobody else in the keys file may sign " + name + '.';
}

bool CommandKeys::readActions(const Json &list, const std::string &what, std::vector<CommandAction> *out, std::string *why)
{
    if (!list.isArray()) return reject(why, what + " must be a list of actions");
    for (const Json &e : list.array()) {
        const auto a = e.isString() ? CommandCodec::actionFromName(e.asString()) : std::nullopt;
        if (!a) return reject(why, what + ": unknown action '" + SignerLabel::revealed(e.asString().substr(0, 40)) + "'");
        if (std::find(out->begin(), out->end(), *a) != out->end()) return reject(why, what + ": '" + e.asString() + "' is listed twice");
        out->push_back(*a);
    }
    return true;
}

bool CommandKeys::readKey(const Json &e, std::string *why)
{
    const std::string at = "command_keys[" + std::to_string(m_keys.size()) + "]";
    if (!e.isObject()) return reject(why, at + " must be an object");
    for (const auto &[name, value] : e.object())
        if (name != "key" && name != "label" && name != "actions") return reject(why, at + ": unknown field '" + name + "'");
    const auto raw = Crypto::fromBase64(e["key"].asString(), Crypto::kPublicKeyBytes);
    if (!raw) return reject(why, at + ".key must be a base64 Ed25519 public key (32 bytes)");
    CommandKey k;
    k.publicKey = *raw;
    k.label = e["label"].asString();
    if (e.contains("label") && (!e["label"].isString() || !SignerLabel::valid(k.label)))
        return reject(why, at + ".label must be one line of 1 to 60 characters, with no control, invisible or text-direction characters");
    if (!readActions(e["actions"], at + ".actions", &k.actions, why)) return false;
    if (k.actions.empty()) return reject(why, at + ".actions is empty: the key could sign nothing");
    for (const CommandKey &o : m_keys) {
        if (o.publicKey == k.publicKey) return reject(why, at + ".key is already in the list");
        if (!k.label.empty() && SignerLabel::folded(o.label) == SignerLabel::folded(k.label)) return reject(why, at + ".label looks the same as another key's");
    }
    m_keys.push_back(std::move(k));
    return true;
}

bool CommandKeys::readKeys(const Json &list, std::string *why)
{
    if (!list.isArray() || list.size() > kMaxKeys) return reject(why, "command_keys must be a list of at most 64 keys");
    // an empty list could be read as "nobody" or as "the publisher key": it is neither
    if (list.size() == 0) return reject(why, "command_keys is empty: list at least one key, or leave it out to use public_key");
    return std::all_of(list.array().begin(), list.array().end(), [&](const Json &e) { return readKey(e, why); });
}

bool CommandKeys::readCosign(const Json &list, std::string *why)
{
    if (!readActions(list, "require_cosign", &m_cosign, why)) return false;
    for (const CommandAction a : m_cosign) {
        // someone waits at both ends of a live session, and its keys are used once
        if (a == CommandAction::Desktop || a == CommandAction::Terminal) return reject(why, "require_cosign: " + CommandCodec::actionName(a) + " can't wait for a second signature; leave it out of every key's actions to forbid it");
        const auto able = std::count_if(m_keys.begin(), m_keys.end(), [a](const CommandKey &k) { return k.allows(a); });
        if (able < 2) return reject(why, "require_cosign: " + CommandCodec::actionName(a) + " needs two keys in command_keys that may sign it, and has " + std::to_string(able));
    }
    return true;
}

std::optional<CommandKeys> CommandKeys::read(const Json &config, std::string *why)
{
    CommandKeys out;
    if (config.contains("command_keys") && !out.readKeys(config["command_keys"], why)) return std::nullopt;
    if (config.contains("require_cosign") && !out.readCosign(config["require_cosign"], why)) return std::nullopt;
    return out;
}

Json CommandKeys::toJson() const
{
    const auto names = [](const std::vector<CommandAction> &actions) {
        Json list = Json::Array{};
        for (const CommandAction a : actions) list.push(CommandCodec::actionName(a));
        return list;
    };
    Json keys = Json::Array{}, o;
    for (const CommandKey &k : m_keys) {
        Json one = Json().set("key", Crypto::toBase64(k.publicKey)).set("actions", names(k.actions));
        if (!k.label.empty()) one.set("label", k.label);
        keys.push(std::move(one));
    }
    o.set("command_keys", std::move(keys));
    return m_cosign.empty() ? o : o.set("require_cosign", names(m_cosign));
}

std::optional<CommandKeys> CommandKeys::load(const std::string &file, std::string *why)
{
    const auto text = base::Fs::readFile(file, 1 << 20, why);
    const auto doc = text ? Json::parse(*text, why) : std::nullopt;
    if (!doc) return std::nullopt;
    if (!doc->isObject() || !doc->contains("command_keys")) { reject(why, "it has no command_keys"); return std::nullopt; }
    return read(*doc, why);
}

} // namespace updraft::fleet

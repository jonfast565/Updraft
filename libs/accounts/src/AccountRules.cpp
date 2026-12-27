#include "updraft/accounts/AccountRules.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <array>

namespace updraft::accounts
{

using base::Text;

namespace
{

// Long enough to pass the length check and still among the first an attacker tries.
constexpr std::array kCommon =
{
    "123456789012", "1234567890123", "12345678901234", "123456789012345", "1234567890123456", "0123456789012",
    "012345678910", "098765432109", "123123123123", "121212121212", "112233445566", "111222333444", "123456123456",
    "123456654321", "12345678910", "1234567891011", "password1234", "password12345", "password123456", "password123!",
    "passwordpassword", "password2024", "password2025", "password2026", "password2027", "mypassword123",
    "mypassword1234", "newpassword1", "newpassword123", "passw0rd1234", "p@ssw0rd1234", "p@ssword1234", "p@ssw0rd123!",
    "qwertyuiop12", "qwertyuiop123", "qwertyuiop[]", "qwertyuiopasdf", "qwertyqwerty", "qwerty123456", "qwerty1234567",
    "1qaz2wsx3edc", "1q2w3e4r5t6y", "1qazxsw23edc", "zaq12wsxcde3", "zxcvbnm12345", "asdfghjkl123", "asdfasdfasdf",
    "abcdefghijkl", "abcdefghijklm", "abcd12345678", "abc123456789", "abcabcabcabc", "aabbccddeeff", "administrator",
    "administrator1", "adminadminadmin", "admin1234567", "admin12345678", "admin123456789", "adminpassword",
    "admin@123456", "rootrootroot", "rootpassword", "letmeinletmein", "letmein12345", "letmeinplease", "welcome12345",
    "welcome123456", "welcomewelcome", "changeme1234", "changemechangeme", "changemenow1", "iloveyou1234",
    "iloveyou12345", "iloveyouiloveyou", "sunshine1234", "princess1234", "football1234", "baseball1234", "superman1234",
    "trustno1trustno1", "dragondragon", "monkeymonkey", "whateverwhatever", "computer1234", "internet1234",
    "secretsecret", "secret123456", "supersecret1", "testtesttest", "test12345678", "testpassword", "defaultpassword",
    "temppassword", "temporary123", "unknownunknown", "correcthorsebatterystaple", "correct horse battery staple",
    "updraftupdraft", "updraft12345", "updraftfleet"
};

bool nameChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == '@' || c == '+';
}

// Characters that are invisible or change the direction of the text around them, which could make one name look like another.
bool deceptive(char16_t c)
{
    return c < 0x20 || (c >= 0x7f && c < 0xa0) || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) ||
           (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || c == 0xfffd || c == 0x061c || c == 0x00ad;
}

} // namespace

std::string AccountRules::userName(std::string_view typed)
{
    const std::string n = Text::lower(typed);
    const bool ok = !n.empty() && n.size() <= 64 && std::all_of(n.begin(), n.end(), nameChar) &&
                    (std::isalnum(static_cast<unsigned char>(n[0])) != 0);
    return ok ? n : std::string();
}

std::string AccountRules::checkDisplayName(const std::string& name)
{
    const std::u16string wide = Text::toUtf16(name);

    if (wide.size() > 100)
    {
        return "the display name is longer than 100 characters";
    }

    if (std::any_of(wide.begin(), wide.end(), deceptive))
    {
        return "the display name has characters that do not show";
    }

    return {};
}

std::string AccountRules::checkKeyName(const std::string& name)
{
    if (name.empty())
    {
        return "Give the access key a name.";
    }

    if (Text::toUtf16(name).size() > 40)
    {
        return "The name is longer than 40 characters.";
    }

    return checkDisplayName(name).empty() ? std::string() : std::string("The name has characters that do not show.");
}

std::string AccountRules::normalPassword(std::string_view typed)
{
    return Text::nfc(typed);
}

std::string AccountRules::checkPassword(const std::string& password, const std::string& userName)
{
    if (password.size() > kMaxPassword)
    {
        return "the password is too long";
    }

    if (Text::utf16Length(password) < kMinPassword)
    {
        return "the password needs at least " + std::to_string(kMinPassword) + " characters";
    }

    const std::string low = Text::lowerUnicode(password);

    const bool oneChar = low.find_first_not_of(low[0]) == std::string::npos;
    if (oneChar || std::find(kCommon.begin(), kCommon.end(), low) != kCommon.end())
    {
        return "that password is too common";
    }

    if (!userName.empty() && low.find(userName) != std::string::npos && low.size() < userName.size() + 8)
    {
        return "the password is mostly the user name";
    }

    return {};
}

std::string AccountRules::checkFingerprint(const std::string& hex)
{
    const bool ok = hex.size() == 64 && std::all_of(hex.begin(), hex.end(),
                                                    [](char c)
                                                    {
                                                        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                                    });
    return hex.empty() || ok ? std::string() : "a key fingerprint is 64 hex digits (the SHA-256 of the public key)";
}

} // namespace updraft::accounts

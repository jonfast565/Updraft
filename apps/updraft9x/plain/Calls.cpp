#include "Calls.h"

#include "updraft/base/Text.h"

namespace updraft::plain_setup
{

using base::Text;

std::wstring Calls::wide(const std::string& utf8)
{
    const std::u16string text = Text::toUtf16(utf8); // Windows 95 can't read UTF-8 itself

    return { text.begin(), text.end() };
}

std::string Calls::utf8(const std::wstring& text)
{
    return Text::fromUtf16(std::u16string(text.begin(), text.end()));
}

std::string Calls::ansi(const std::string& utf8)
{
    const std::wstring text = wide(utf8);
    std::string out(text.size() * 2 + 1, '\0');
    const int count =
        WideCharToMultiByte(CP_ACP, 0, text.data(), int(text.size()), out.data(), int(out.size()), "_", nullptr);

    out.resize(std::size_t(count));
    return out;
}

bool Calls::isShown(const std::string& utf8)
{
    return isNt() || fromAnsi(ansi(utf8)) == utf8;
}

std::string Calls::fromAnsi(const std::string& text)
{
    std::wstring out(text.size() + 1, L'\0');
    const int count = MultiByteToWideChar(CP_ACP, 0, text.data(), int(text.size()), out.data(), int(out.size()));

    out.resize(std::size_t(count));
    return utf8(out);
}

std::string Calls::programFile()
{
    if (isNt())
    {
        wchar_t path[MAX_PATH];

        return utf8(std::wstring(path, GetModuleFileNameW(nullptr, path, MAX_PATH)));
    }

    char path[MAX_PATH];

    return fromAnsi(std::string(path, GetModuleFileNameA(nullptr, path, MAX_PATH)));
}

void Calls::setText(HWND window, const std::string& text)
{
    isNt() ? SetWindowTextW(window, wide(text).c_str()) : SetWindowTextA(window, ansi(text).c_str());
}

std::string Calls::textOf(HWND window)
{
    constexpr int kLongest = 1024;

    if (isNt())
    {
        wchar_t text[kLongest];

        return utf8(std::wstring(text, std::size_t(GetWindowTextW(window, text, kLongest))));
    }

    char text[kLongest];

    return fromAnsi(std::string(text, std::size_t(GetWindowTextA(window, text, kLongest))));
}

} // namespace updraft::plain_setup

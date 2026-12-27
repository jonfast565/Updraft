#include "Formatter.h"

#include "Braces.h"
#include "Spacing.h"
#include "TokenReader.h"

#include "clang/Format/Format.h"
#include "clang/Tooling/Core/Replacement.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace conventions {

namespace {

std::string withoutSpace(std::string_view text)
{
    std::string out;
    std::copy_if(text.begin(), text.end(), std::back_inserter(out), [](unsigned char c) {
        return !std::isspace(c) && c != '\\';
    });
    return out;
}

bool isBrace(const Token &token)
{
    return token.is("{") || token.is("}");
}

} // namespace

Formatter::Formatter(const std::filesystem::path &style)
{
    std::ifstream in(style, std::ios::binary);
    m_style = std::string(std::istreambuf_iterator<char>(in), {});
    if (m_style.empty()) {
        throw std::runtime_error("can't read " + style.string());
    }
}

Project::Texts Formatter::format(const Project::Texts &texts) const
{
    Project::Texts out = texts;
    std::vector<std::pair<const std::string, std::string> *> work;
    for (auto &entry : out) {
        work.push_back(&entry);
    }
    std::atomic<std::size_t> next = 0;
    std::mutex lock;
    std::string problem;
    const auto run = [&] {
        for (std::size_t i = next++; i < work.size(); i = next++) {
            try {
                work[i]->second = format(work[i]->first, work[i]->second);
            } catch (const std::exception &error) {
                const std::lock_guard guard(lock);
                problem += std::string(error.what()) + "\n";
            }
        }
    };
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < std::max(2U, std::thread::hardware_concurrency()) - 1; ++i) {
        threads.emplace_back(run);
    }
    threads.clear();
    if (!problem.empty()) {
        throw std::runtime_error(problem);
    }
    return out;
}

std::string Formatter::format(const std::string &path, const std::string &text) const
{
    std::string now = Braces::added(text);
    // The second pass settles what the first one moved.
    for (int pass = 0; pass < 8; ++pass) {
        clang::format::FormatStyle style = clang::format::getLLVMStyle();
        const bool isObjC = path.ends_with(".mm") || now.find("@interface") != std::string::npos;
        style.Language = isObjC ? clang::format::FormatStyle::LK_ObjC : clang::format::FormatStyle::LK_Cpp;
        if (clang::format::parseConfiguration(m_style, &style)) {
            throw std::runtime_error(".clang-format is not understood");
        }
        const clang::tooling::Range all(0, unsigned(now.size()));
        const auto edits = clang::format::reformat(style, now, {all}, path);
        auto after = clang::tooling::applyAllReplacements(now, edits);
        if (!after) {
            llvm::consumeError(after.takeError());
            throw std::runtime_error(path + ": the edits don't fit");
        }
        const std::string spaced = Spacing::spaced(*after); // the comments beside code line up by paragraph
        if (spaced == now) {
            break;
        }
        now = spaced;
    }
    compare(path, text, now);
    return now;
}

void Formatter::compare(const std::string &path, const std::string &before, const std::string &after)
{
    const std::vector<Token> old = TokenReader::read(before);
    const std::vector<Token> now = TokenReader::read(after);
    std::size_t at = 0;
    for (const Token &token : now) {
        if (at < old.size() && withoutSpace(old[at].text) == withoutSpace(token.text)) {
            ++at;
        } else if (!isBrace(token)) {
            throw std::runtime_error(path + ": formatting would change the code at " + std::string(token.text));
        }
    }
    if (at != old.size()) {
        throw std::runtime_error(path + ": formatting would lose code at " + std::string(old[at].text));
    }
}

} // namespace conventions

#include "updraft/legacy/FileLine.h"

#include "Ini.h"
#include "IniReader.h"
#include "updraft/base/Text.h"
#include "updraft/files/CodeWords.h"
#include "updraft/files/Listed.h"
#include "updraft/files/Names.h"
#include "updraft/legacy/Files.h"

#include <algorithm>
#include <array>

namespace updraft::legacy
{

using base::Text;
using files::FileBook;
using RowState = FileBook::State;

namespace
{

constexpr std::array<const char*, 3> kWishNames{ "stop", "pause", "resume" };
constexpr std::size_t kMostWishes = 4096; // bytes

} // namespace

const char* FileLine::name(Wish wish)
{
    return kWishNames[std::size_t(wish)];
}

// In the words of the agent's window.
std::string FileLine::said(const FileBook::Row& row)
{
    using Kind = files::Operation::Kind;

    struct Words
    {
        Kind kind;
        const char* before;
        const char* after;
    };

    static constexpr Words kWords[] =
    {
        {
            Kind::Get,
            "Sending ",
            " to "
        },
        {
            Kind::Send,
            "Receiving ",
            " from "
        },
        {
            Kind::Copy,
            "Copying ",
            " for "
        },
        {
            Kind::Move,
            "Moving ",
            " for "
        },
        {
            Kind::MakeFolder,
            "Making the folder ",
            " for "
        },
        {
            Kind::Rename,
            "Renaming ",
            " for "
        },
        {
            Kind::Delete,
            "Deleting ",
            " for "
        }
    };

    std::string what = files::Names::last(row.op.paths.front());

    if (row.op.paths.size() > 1)
    {
        what += " and " + std::to_string(row.op.paths.size() - 1) + " more";
    }

    for (const Words& w : kWords)
    {
        if (w.kind == row.op.kind)
        {
            return w.before + what + w.after + row.op.by;
        }
    }

    return what;
}

std::string FileLine::stateOf(const FileBook::Row& row, int percent)
{
    switch (row.state)
    {
    case RowState::Waiting:
        return "Waiting";
    case RowState::Running:
        return percent < 0 ? "Running" : "Running, " + std::to_string(percent) + "%";
    case RowState::Paused:
        return "Paused";
    case RowState::Away:
        return row.op.command.empty() ? "Waiting for " + row.op.by + "'s console" : "Waiting for the fleet server";
    case RowState::Done:
        return "Done";
    case RowState::Removed:
        return "Stopped";
    case RowState::Failed:
        break;
    }

    const std::string why = files::CodeWords::of(row.code);

    return "Not done: " + (why.empty() ? row.code : why);
}

FileLine FileLine::of(const FileBook::Row& row)
{
    const int thousandths = files::Listed::of(row, {}).thousandths();
    FileLine out;

    out.number = row.op.number;
    out.percent = thousandths < 0 ? -1 : thousandths / 10;
    out.text = said(row);
    out.state = stateOf(row, out.percent);
    out.over = row.over();
    out.failed = row.state == RowState::Failed;
    out.paused = row.state == RowState::Paused;

    return out;
}

FileLine FileLine::session(const std::string& by)
{
    FileLine out;

    out.number = kSession;
    out.text = by + " has this computer's files open";
    out.state = "Connected";

    return out;
}

std::string FileLine::ini(const std::vector<FileLine>& all)
{
    Ini out;

    for (std::size_t i = 0; i < all.size() && i < kMost; ++i)
    {
        const FileLine& one = all[i];

        out.section("File" + std::to_string(i + 1));
        out.value("Number", std::to_string(one.number));
        out.value("Text", one.text); // its names have nothing invisible in them: files::Names::part
        out.value("State", one.state);
        out.value("Percent", one.percent < 0 ? std::string() : std::to_string(one.percent));
        out.value("Over", one.over);
        out.value("Failed", one.failed);
        out.value("Paused", one.paused);
    }

    return out.take();
}

std::vector<FileLine> FileLine::read(std::string_view ini)
{
    const IniReader in(ini);
    std::vector<FileLine> out;

    for (std::string section = "File1"; in.has(section) && out.size() < kMost;
         section = "File" + std::to_string(out.size() + 1))
    {
        FileLine one;
        std::int64_t percent = -1;

        Text::toUInt64(in.text(section, "Number"), &one.number);
        one.text = in.text(section, "Text");
        one.state = in.text(section, "State");
        one.percent = Text::toInt64(in.text(section, "Percent"), &percent) && percent <= 100 ? int(percent) : -1;
        one.over = in.flag(section, "Over");
        one.failed = in.flag(section, "Failed");
        one.paused = in.flag(section, "Paused");
        out.push_back(std::move(one));
    }

    return out;
}

std::string FileLine::line(Wished wished)
{
    return std::string(name(wished.wish)) + " " + std::to_string(wished.number) + "\n";
}

bool FileLine::ask(Host& host, const std::string& folder, Wished wished, std::string* why)
{
    const std::string path = host.paths().join(folder, kWishes);
    std::string ignored;
    const std::string before = Files::read(host, path, kMostWishes, &ignored).value_or("");

    return Files::write(host, path, before + line(wished), why);
}

std::vector<FileLine::Wished> FileLine::wishes(Host& host, const std::string& folder)
{
    const std::string path = host.paths().join(folder, kWishes);
    std::string ignored;
    const auto text = Files::read(host, path, kMostWishes, &ignored);
    std::vector<Wished> out;

    if (!text)
    {
        return out;
    }

    host.remove(path);

    for (const std::string& line : Text::split(*text, '\n'))
    {
        const std::size_t space = line.find(' ');
        const auto known = std::ranges::find(kWishNames, line.substr(0, space));
        Wished one;
        if (known != kWishNames.end() && space != std::string::npos &&
            Text::toUInt64(line.substr(space + 1), &one.number))
        {
            one.wish = Wish(known - kWishNames.begin());
            out.push_back(one);
        }
    }

    return out;
}

} // namespace updraft::legacy

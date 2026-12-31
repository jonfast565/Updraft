#include "updraft/fleet_forms/ResultsRead.h"

#include "updraft/base/Text.h"
#include "updraft/results/Groups.h"
#include "updraft/results/LineDiff.h"
#include "updraft/results/PlainText.h"

namespace updraft::fleet_ui
{

using results::Groups;
using results::ResultFile;
using results::Row;
using ui_style::Tone;

QString ResultsRead::q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString ResultsRead::clean(const std::string& s)
{
    return q(results::PlainText::clean(s));
}

Tone ResultsRead::toneOf(Row::State s)
{
    return s == Row::State::Succeeded ? Tone::Success
           : s == Row::State::Failed  ? Tone::Danger
           : s == Row::State::Running ? Tone::Accent
                                      : Tone::Warning;
}

QString ResultsRead::progress(const results::Report& r)
{
    const results::Summary summary = r.summary();

    return (summary.complete() ? QString() : QStringLiteral("Partial: ")) + q(summary.progress());
}

Tone ResultsRead::progressTone(const results::Report& r)
{
    const results::Summary summary = r.summary();

    return !summary.complete()                                        ? Tone::Warning
           : summary.count(Row::State::Failed)                        ? Tone::Danger
           : summary.count(Row::State::Succeeded) == summary.machines ? Tone::Success
                                                                      : Tone::Warning;
}

std::vector<std::size_t> ResultsRead::candidates(const results::Report& r, const Filter& f)
{
    std::vector<std::size_t> out;

    for (std::size_t i = 0; i < r.rows.size(); ++i)
    {
        const Row& row = r.rows[i];
        if ((f.state < 0 || int(row.state) == f.state) && (f.ring < 0 || row.ring == f.ring) &&
            (f.only.isEmpty() || f.only.contains(q(row.machine))))
        {
            out.push_back(i);
        }
    }

    return out;
}

std::shared_ptr<ResultsRead::Answer> ResultsRead::answer(const results::Report& r, const results::TextStore& texts,
                                                         const Filter& f, const std::atomic<bool>& cancelled)
{
    auto answer = std::make_shared<Answer>();

    const std::string find = f.find.toStdString();
    const std::string name = base::Text::lower(find);
    for (const std::size_t i : candidates(r, f))
    {
        if (cancelled)
        {
            return nullptr;
        }

        const Row& row = r.rows[i];
        if (find.empty() || base::Text::contains(base::Text::lower(row.name), name) || texts.contains(row.out, find) ||
            texts.contains(row.err, find))
        {
            answer->which.push_back(i);
        }
    }

    const auto isCancelled = [&cancelled]
    {
        return cancelled.load();
    };

    answer->groups = Groups::outputFirst(r) ? Groups::byOutput(r, answer->which, texts, f.ignore, isCancelled)
                                            : Groups::byOutcome(r, answer->which);
    answer->table = results::ValueTable::of(r, answer->which, texts);
    return answer;
}

QString ResultsRead::shown(const std::string& key, const results::TextStore& texts)
{
    bool cut = false;
    QString text = clean(texts.text(key, kMaxShown, &cut));

    if (cut)
    {
        text += QStringLiteral("\n[Only the first %1 MiB are shown here; Save… writes all of it.]\n")
                    .arg(kMaxShown / (1024 * 1024));
    }

    return text;
}

QString ResultsRead::outputOf(const Row& r, const results::TextStore* texts)
{
    QString text;

    if (r.text == Row::Text::None)
    {
        return q(r.stateText()) + QStringLiteral(": it has no output.");
    }

    if (const std::string note = r.textNote(); !note.empty())
    {
        text = u'[' + q(note) + QStringLiteral("]\n");
    }

    if (!r.hasText() || !texts)
    {
        return text;
    }

    text += shown(r.out, *texts);

    if (r.err.empty())
    {
        return text;
    }

    if (!r.out.empty() && !text.endsWith(u'\n'))
    {
        text += u'\n';
    }

    return text + QStringLiteral("--- stderr ---\n") + shown(r.err, *texts);
}

QString ResultsRead::difference(const results::Report& r, const results::Group& largest, const Row& row,
                                const results::TextStore* texts)
{
    const Row& first = r.rows[largest.rows[0]];
    const auto lines =
        results::LineDiff::between(outputOf(first, texts).toStdString(), outputOf(row, texts).toStdString());

    return QStringLiteral("- %1 (%2)\n+ %3\n\n").arg(clean(first.name), clean(largest.label), clean(row.name)) +
           q(results::LineDiff::text(lines));
}

QString ResultsRead::named(const QStringList& names)
{
    constexpr int kSome = 20;

    return names.size() <= kSome ? names.join(QStringLiteral(", "))
                                 : names.mid(0, kSome).join(QStringLiteral(", ")) +
                                       QStringLiteral(" and %1 more").arg(names.size() - kSome);
}

QString ResultsRead::copied(const results::Report& r, const results::TextStore& texts, const ResultFile::Options& o)
{
    std::string out;
    constexpr std::size_t kMost = 8 * 1024 * 1024; // a clipboard, not an archive

    const auto why = [&out](std::string_view s)
    {
        out.append(s);
        return out.size() < kMost;
    };

    ResultFile::write(r, texts, o, why);

    if (out.size() >= kMost)
    {
        out += "\n[Cut at 8 MiB; save the results to a file for all of them.]\n";
    }

    return q(base::Text::sanitizeUtf8(out));
}

QStringList ResultsRead::filters()
{
    return
    {
        QStringLiteral("Text (*.txt)"), QStringLiteral("CSV, one row per machine (*.csv)"),
        QStringLiteral("JSON (*.json)")
    };
}

ResultFile::Format ResultsRead::formatOf(const QString& path, const QString& filter)
{
    const bool plain = path.endsWith(QLatin1String(".txt"));

    if (path.endsWith(QLatin1String(".csv")) || (filter == filters()[1] && !plain))
    {
        return ResultFile::Format::Csv;
    }

    return path.endsWith(QLatin1String(".json")) || (filter == filters()[2] && !plain) ? ResultFile::Format::Json
                                                                                       : ResultFile::Format::Text;
}

QString ResultsRead::save(const QString& path, const results::Report& r, const results::TextStore& texts,
                          const ResultFile::Options& o, bool* ok)
{
    std::string why;
    *ok = ResultFile::save(path.toStdString(), r, texts, o, &why);

    return *ok ? QStringLiteral("Saved to %1, readable only by you. Output can hold secrets.").arg(path)
               : QStringLiteral("Couldn't save the results: %1.").arg(q(why));
}

} // namespace updraft::fleet_ui

#include "updraft/fleet_forms/MacroForm.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/Keys.h"

#include <QFileDialog>
#include <QLocale>

#include <algorithm>
#include <cmath>

namespace updraft::fleet_ui
{

using fleet::KeyCombo;
using fleet::Keys;
using fleet::Macro;
using fleet::MacroStep;
using fleet::MouseButton;
using Number = Macro::Number;

namespace
{

constexpr std::uint16_t kModifiers[] = { Keys::kCtrl, Keys::kShift, Keys::kAlt, Keys::kMeta };
constexpr MouseButton kButtons[] =
{
    MouseButton::Left, MouseButton::Right, MouseButton::Middle, MouseButton::Back, MouseButton::Forward
};
constexpr double kPercent = 100; // positions are said in percent of the display

} // namespace

QString MacroForm::capital(QString s)
{
    if (!s.isEmpty())
    {
        s[0] = s[0].toUpper();
    }

    return s;
}

QString MacroForm::keyName(std::uint16_t usage)
{
    return capital(QString::fromStdString(Keys::name(usage)));
}

QString MacroForm::plain(double v)
{
    return QString::number(std::round(v * 100) / 100, 'g', 12);
}

const std::vector<MacroForm::Field>& MacroForm::fieldsOf(Kind kind)
{
    using S = MacroStep;

    static const std::vector<Field> none;

    static const std::vector<Field> move
    {
        {
            "x",
            QT_TR_NOOP("Across"),
            "%",
            Number::Position,
            kPercent,
            &S::x,
            nullptr
        },
        {
            "y",
            QT_TR_NOOP("Down"),
            "%",
            Number::Position,
            kPercent,
            &S::y,
            nullptr
        },
        {
            "ms",
            QT_TR_NOOP("Takes"),
            "ms",
            Number::Duration,
            1,
            nullptr,
            &S::ms
        }
    };

    static const std::vector<Field> click
    {
        {
            "count",
            QT_TR_NOOP("Clicks"),
            "",
            Number::Clicks,
            1,
            nullptr,
            &S::count
        }
    };

    static const std::vector<Field> wait
    {
        {
            "ms",
            QT_TR_NOOP("For"),
            "ms",
            Number::Wait,
            1,
            nullptr,
            &S::ms
        }
    };

    static const std::vector<Field> scroll
    {
        {
            "dx",
            QT_TR_NOOP("Right"),
            QT_TR_NOOP("lines"),
            Number::Lines,
            1,
            nullptr,
            &S::dx
        },
        {
            "dy",
            QT_TR_NOOP("Down"),
            QT_TR_NOOP("lines"),
            Number::Lines,
            1,
            nullptr,
            &S::dy
        }
    };

    static const std::vector<Field> drag
    {
        {
            "x",
            QT_TR_NOOP("From across"),
            "%",
            Number::Position,
            kPercent,
            &S::x,
            nullptr
        },
        {
            "y",
            QT_TR_NOOP("From down"),
            "%",
            Number::Position,
            kPercent,
            &S::y,
            nullptr
        },
        {
            "toX",
            QT_TR_NOOP("To across"),
            "%",
            Number::Position,
            kPercent,
            &S::toX,
            nullptr
        },
        {
            "toY",
            QT_TR_NOOP("To down"),
            "%",
            Number::Position,
            kPercent,
            &S::toY,
            nullptr
        },
        {
            "ms",
            QT_TR_NOOP("Takes"),
            "ms",
            Number::Duration,
            1,
            nullptr,
            &S::ms
        }
    };

    switch (kind)
    {
    case Kind::Move:
        return move;
    case Kind::Click:
        return click;
    case Kind::Wait:
        return wait;
    case Kind::Scroll:
        return scroll;
    case Kind::Drag:
        return drag;
    default:
        return none;
    }
}

MacroForm::MacroForm(QObject* parent)
    : QObject(parent),
      m_pick(
          [](bool save, const QString& name)
          {
              const QString kinds = tr("Macros (*.json)");

              return save ? QFileDialog::getSaveFileName(nullptr, tr("Save the macro"), name, kinds)
                          : QFileDialog::getOpenFileName(nullptr, tr("Macro file"), {}, kinds);
          }),
      m_rows({ "number", "what", "words", "problem" }),
      m_numbers({ "label", "unit", "text", "problem" })
{
    edited();
}

QStringList MacroForm::kinds()
{
    return
    {
        tr("Move"), tr("Click"), tr("Wait"), tr("Key"), tr("Text"), tr("Press"), tr("Release"), tr("Scroll"), tr("Drag")
    };
}

QStringList MacroForm::buttons()
{
    return { tr("Left"), tr("Right"), tr("Middle"), tr("Back"), tr("Forward") };
}

QStringList MacroForm::keys()
{
    QStringList out;

    for (const std::uint16_t u : Keys::all())
    {
        out << keyName(u);
    }

    return out;
}

QStringList MacroForm::modifiers()
{
    QStringList out;

    for (const std::uint16_t u : kModifiers)
    {
        out << keyName(u);
    }

    return out;
}

void MacroForm::load(const Macro& m)
{
    m_name = QString::fromStdString(m.name);
    m_display = QString::number(m.display);
    m_repeat = QString::number(m.repeat);
    m_steps.clear();

    for (const MacroStep& s : m.steps)
    {
        m_steps.push_back({ QString::number(++m_nextKey), s, {} });
    }

    m_chosen.clear();
    m_problem.clear();
    edited();
}

Macro MacroForm::built() const
{
    Macro macro;
    macro.name = m_name.toStdString();
    macro.display = m_display.toInt();
    macro.repeat = m_repeat.toInt();

    for (const Step& s : m_steps)
    {
        macro.steps.push_back(s.step);
    }

    return macro;
}

std::optional<Macro> MacroForm::macro() const
{
    return m_whyNot.isEmpty() ? std::optional(built()) : std::nullopt;
}

QString MacroForm::nameProblem() const
{
    return m_name.isEmpty() || Macro::goodName(m_name.toStdString()) ? QString()
                                                                     : tr("One line of at most 80 characters.");
}

QString MacroForm::displayProblem() const
{
    return number(m_display, Number::Display) ? QString() : numberProblem(Number::Display);
}

QString MacroForm::repeatProblem() const
{
    return number(m_repeat, Number::Repeat) ? QString() : numberProblem(Number::Repeat);
}

QString MacroForm::whyNotAdd() const
{
    return m_steps.size() < Macro::kMaxSteps ? QString() : tr("At most %1 steps.").arg(Macro::kMaxSteps);
}

QString MacroForm::length() const
{
    if (m_steps.empty())
    {
        return {};
    }

    const QString steps = m_steps.size() == 1 ? tr("one step") : tr("%1 steps").arg(m_steps.size());

    return displayProblem().isEmpty() && repeatProblem().isEmpty()
               ? tr("%1, %2 seconds").arg(steps).arg(double(built().durationMs()) / 1000, 0, 'f', 1)
               : steps;
}

// What a field may be, in a sentence.
QString MacroForm::numberProblem(Number rule, double scale)
{
    const Macro::Range range = Macro::range(rule);

    return tr("%1 to %2.").arg(plain(range.low * scale), plain(range.high * scale));
}

std::optional<double> MacroForm::number(const QString& text, Number rule, double scale)
{
    bool ok = false;
    const double v = QString(text).replace(QLatin1Char(','), QLatin1Char('.')).trimmed().toDouble(&ok) / scale;

    return ok && Macro::range(rule).holds(v) ? std::optional(v) : std::nullopt;
}

bool MacroForm::numbersHold(const Step& s)
{
    const auto& fields = fieldsOf(s.step.kind);

    const auto matches = [&](const Field& f)
    {
        const auto constFind = s.typed.constFind(QLatin1String(f.name));

        return constFind == s.typed.constEnd() || number(*constFind, f.rule, f.scale);
    };

    return std::ranges::all_of(fields, matches);
}

QString MacroForm::problemOf(const Step& s) const
{
    if (!numbersHold(s))
    {
        return tr("A number is missing or out of range.");
    }

    if (s.step.kind == Kind::Text)
    {
        return Macro::goodText(s.step.text) ? QString() : tr("1 to %1 characters.").arg(Macro::kMaxText);
    }

    const bool keyed = s.step.kind == Kind::Key || s.step.kind == Kind::Press || s.step.kind == Kind::Release;
    if (keyed && Keys::name(s.step.keys.key).empty())
    {
        return tr("Choose a key.");
    }

    return QString::fromStdString(Macro::stepProblem(s.step));
}

QString MacroForm::judge(const std::optional<Macro::Fault>& held) const
{
    if (m_steps.empty())
    {
        return tr("Add a step, or record some.");
    }

    if (m_name.isEmpty())
    {
        return tr("Give the macro a name.");
    }

    if (!nameProblem().isEmpty() || !displayProblem().isEmpty() || !repeatProblem().isEmpty())
    {
        return tr("Something above is not right yet.");
    }

    for (std::size_t i = 0; i < m_steps.size(); ++i)
    {
        if (!problemOf(m_steps[i]).isEmpty())
        {
            return tr("Step %1 is not right yet.").arg(i + 1);
        }
    }

    if (held)
    {
        return tr("Step %1: %2.").arg(held->step + 1).arg(QString::fromStdString(held->why));
    }

    std::string why; // the last word: what is played is what a machine reads
    Macro back;

    return Macro::read(Macro::toJson(built()), &back, &why) ? QString()
                                                            : capital(QString::fromStdString(why)) + QLatin1Char('.');
}

void MacroForm::edited()
{
    std::vector<MacroStep> plainSteps;

    for (const Step& s : m_steps)
    {
        plainSteps.push_back(s.step);
    }

    const auto matches = [this](const Step& s)
    {
        return problemOf(s).isEmpty();
    };

    const bool complete = std::ranges::all_of(m_steps, matches);
    const auto held = complete ? Macro::heldWrongly(plainSteps) : std::nullopt;
    QList<QVariantMap> rows;

    const QStringList names = kinds();
    for (std::size_t i = 0; i < m_steps.size(); ++i)
    {
        const Step& step = m_steps[i];
        QString why = problemOf(step);

        if (held && held->step == i)
        {
            why = capital(QString::fromStdString(held->why)) + QLatin1Char('.');
        }

        rows << QVariantMap
        {
            {
                "key",
                step.key
            },
            {
                "number",
                int(i) + 1
            },
            {
                "what",
                names[int(step.step.kind)]
            },
            {
                "words",
                words(step.step)
            },
            {
                "problem",
                why
            }
        };
    }

    m_rows.put(rows);
    m_whyNot = judge(held);
    showNumbers();
    emit changed();
}

int MacroForm::at() const
{
    const auto hasKey = [this](const Step& s)
    {
        return s.key == m_chosen;
    };

    const auto it = std::ranges::find_if(m_steps, hasKey);

    return m_chosen.isEmpty() || it == m_steps.end() ? -1 : int(it - m_steps.begin());
}

void MacroForm::setChosen(const QString& key)
{
    m_chosen = key;
    edited();
}

int MacroForm::kind() const
{
    return now() ? int(now()->step.kind) : -1;
}

void MacroForm::showNumbers()
{
    QList<QVariantMap> rows;

    const Step* step = now();
    if (step)
    {
        for (const Field& f : fieldsOf(step->step.kind))
        {
            const QString name = QLatin1String(f.name);
            const double value = f.real ? step->step.*f.real : double(step->step.*f.whole);
            const QString text = step->typed.value(name, plain(value * f.scale));
            const bool bad = step->typed.contains(name) && !number(text, f.rule, f.scale);
            rows << QVariantMap
            {
                {
                    "key",
                    name
                },
                {
                    "label",
                    tr(f.label)
                },
                {
                    "unit",
                    tr(f.unit)
                },
                {
                    "text",
                    text
                },
                {
                    "problem",
                    bad ? numberProblem(f.rule, f.scale) : QString()
                }
            };
        }
    }

    m_numbers.put(rows);
}

// A number that is none stays in its field, and the step is wrong until it is one.
void MacroForm::setNumber(const QString& field, const QString& text)
{
    Step* step = now();

    if (!step)
    {
        return;
    }

    const auto& fields = fieldsOf(step->step.kind);

    const auto matches = [&](const Field& x)
    {
        return field == QLatin1String(x.name);
    };

    const auto found = std::ranges::find_if(fields, matches);

    if (found == fields.end())
    {
        return;
    }

    step->typed[field] = text;

    const auto currentNumber = number(text, found->rule, found->scale);
    if (currentNumber && found->real)
    {
        step->step.*found->real = *currentNumber;
    }
    else if (currentNumber)
    {
        step->step.*found->whole = int(*currentNumber);
    }

    edited();
}

int MacroForm::button() const
{
    return now() ? int(std::find(std::begin(kButtons), std::end(kButtons), now()->step.button) - std::begin(kButtons))
                 : -1;
}

void MacroForm::setButton(int index)
{
    if (!now() || index < 0 || index >= int(std::size(kButtons)))
    {
        return;
    }

    now()->step.button = kButtons[index];
    edited();
}

QString MacroForm::text() const
{
    return now() ? QString::fromStdString(now()->step.text) : QString();
}

QString MacroForm::textProblem() const
{
    return now() && now()->step.kind == Kind::Text ? problemOf(*now()) : QString();
}

void MacroForm::setText(const QString& text)
{
    if (!now() || this->text() == text)
    {
        return;
    }

    now()->step.text = text.toStdString();
    edited();
}

int MacroForm::keyAt() const
{
    const auto all = Keys::all();
    const auto it = now() ? std::ranges::find(all, now()->step.keys.key) : all.end();

    return it == all.end() ? -1 : int(it - all.begin());
}

void MacroForm::setKey(int index)
{
    const auto all = Keys::all();

    if (!now() || index < 0 || index >= int(all.size()))
    {
        return;
    }

    KeyCombo& combo = now()->step.keys;
    combo.key = all[std::size_t(index)];

    std::erase(combo.modifiers, combo.key);
    edited();
}

QList<int> MacroForm::held() const
{
    QList<int> out;

    if (!now() || now()->step.kind != Kind::Key)
    {
        return out;
    }

    const auto& modifiers = now()->step.keys.modifiers;
    for (int i = 0; i < int(std::size(kModifiers)); ++i)
    {
        if (std::ranges::find(modifiers, kModifiers[i]) != modifiers.end())
        {
            out << i;
        }
    }

    return out;
}

void MacroForm::toggleModifier(int index)
{
    if (!now() || now()->step.kind != Kind::Key || index < 0 || index >= int(std::size(kModifiers)))
    {
        return;
    }

    auto& modifiers = now()->step.keys.modifiers;
    if (std::erase(modifiers, kModifiers[index]) == 0 && now()->step.keys.key != kModifiers[index])
    {
        modifiers.push_back(kModifiers[index]);
    }

    edited();
}

void MacroForm::record(const QString& combo)
{
    const auto parsedCombo = KeyCombo::parse(combo.toStdString());

    if (!now() || !parsedCombo)
    {
        return;
    }

    now()->step.keys = *parsedCombo;

    if (now()->step.kind != Kind::Key)
    {
        now()->step.keys.modifiers.clear(); // only a key by itself is held
    }

    edited();
}

QString MacroForm::shown(const KeyCombo& keys)
{
    QStringList parts;

    for (const std::uint16_t m : keys.modifiers)
    {
        parts << keyName(m);
    }

    if (const QString key = keyName(keys.key); !key.isEmpty())
    {
        parts << key;
    }

    return parts.join(QLatin1Char('+'));
}

QString MacroForm::keyText() const
{
    return now() ? shown(now()->step.keys) : QString();
}

QString MacroForm::keyProblem() const
{
    const Step* step = now();
    const int row = step ? m_rows.rowOf(step->key) : -1;
    const bool keyed =
        step && (step->step.kind == Kind::Key || step->step.kind == Kind::Press || step->step.kind == Kind::Release);

    return keyed && row >= 0 ? m_rows.rows()[row].value(QStringLiteral("problem")).toString() : QString();
}

QString MacroForm::words(const MacroStep& s)
{
    const auto at = [](double x, double y)
    {
        return tr("%1 %, %2 %").arg(plain(x * kPercent), plain(y * kPercent));
    };

    const auto times = [](int ms)
    {
        return ms > 0 ? tr(" in %1 ms").arg(ms) : QString();
    };

    switch (s.kind)
    {
    case Kind::Move:
        return at(s.x, s.y) + times(s.ms);
    case Kind::Click:
        return s.count == 1 ? buttons()[int(s.button)] : tr("%1, %2 times").arg(buttons()[int(s.button)]).arg(s.count);
    case Kind::Wait:
        return tr("%1 ms").arg(s.ms);
    case Kind::Key:
    case Kind::Press:
    case Kind::Release:
        return shown(s.keys);
    case Kind::Text:
        return QString::fromStdString(s.text).left(80).replace(QLatin1Char('\n'), QStringLiteral(" ⏎ "));
    case Kind::Scroll:
        return tr("%1 right, %2 down").arg(s.dx).arg(s.dy);
    case Kind::Drag:
        return tr("%1 to %2").arg(at(s.x, s.y), at(s.toX, s.toY)) + times(s.ms);
    }

    return {};
}

void MacroForm::add(int kind)
{
    if (kind < Move || kind > Drag || !whyNotAdd().isEmpty())
    {
        return;
    }

    MacroStep step;
    step.kind = Kind(kind);

    if (step.kind == Kind::Move)
    {
        step.x = step.y = 0.5;
    }

    if (step.kind == Kind::Wait)
    {
        step.ms = 500;
    }

    if (step.kind == Kind::Scroll)
    {
        step.dy = 3;
    }

    if (step.kind == Kind::Drag)
    {
        step.x = step.y = 0.25;
        step.toX = step.toY = 0.75;
        step.ms = 400;
    }

    const auto where = at() < 0 ? m_steps.end() : m_steps.begin() + at() + 1;
    const QString key = QString::number(++m_nextKey);

    m_steps.insert(where, { key, step, {} });
    setChosen(key);
}

// The next one is chosen then, so that several can be removed in a row.
void MacroForm::remove()
{
    const int i = at();

    if (i < 0)
    {
        return;
    }

    m_steps.erase(m_steps.begin() + i);
    setChosen(m_steps.empty() ? QString() : m_steps[std::size_t(std::min(i, int(m_steps.size()) - 1))].key);
}

void MacroForm::move(int by)
{
    const int from = at();
    const int to = from + by;

    if (from < 0 || to < 0 || to >= int(m_steps.size()))
    {
        return;
    }

    Step step = std::move(m_steps[std::size_t(from)]);

    m_steps.erase(m_steps.begin() + from);
    m_steps.insert(m_steps.begin() + to, std::move(step));
    edited();
}

void MacroForm::open()
{
    const QString path = m_pick(false, {});

    if (path.isEmpty())
    {
        return;
    }

    std::string why;

    const auto text = base::Fs::readFile(path.toStdString(), 8 * 1024 * 1024, &why);
    const auto macro = text ? Macro::parse(*text, &why) : std::nullopt;
    if (macro)
    {
        return load(*macro);
    }

    m_problem = tr("That file can't be used: %1.").arg(QString::fromStdString(why));
    emit changed();
}

void MacroForm::save()
{
    const auto currentMacro = macro();
    const QString path = currentMacro ? m_pick(true, m_name + QStringLiteral(".json")) : QString();

    if (path.isEmpty())
    {
        return;
    }

    std::string why;
    const bool ok =
        base::Fs::writeFileAtomic(path.toStdString(), Macro::pretty(*currentMacro), base::Fs::Access::Private,
                                  &why); // what was typed is in it

    m_problem = ok ? QString() : tr("Couldn't save it: %1.").arg(QString::fromStdString(why));
    emit changed();
}

} // namespace updraft::fleet_ui

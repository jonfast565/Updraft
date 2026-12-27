#include "updraft/ide_ui/FieldForm.h"

#include <algorithm>

namespace updraft::ide_ui
{

using uds::FieldIR;

FieldForm::FieldForm(Judge judge, Take take, QObject* parent)
    : QObject(parent),
      m_judge(std::move(judge)),
      m_take(std::move(take))
{}

QString FieldForm::kindName(const std::string& kind)
{
    if (kind == "text")
    {
        return tr("Text");
    }

    if (kind == "check")
    {
        return tr("Checkbox");
    }

    if (kind == "dir")
    {
        return tr("Folder");
    }

    if (kind == "combo")
    {
        return tr("Dropdown");
    }

    if (kind == "radio")
    {
        return tr("Choice");
    }

    return q(kind);
}

void FieldForm::show(const uds::FormSource::Page* page, int field, bool same)
{
    const FieldIR typed = m_now;
    const QString lines = m_choices;
    const QStringList wrong = m_problems;
    const auto* f =
        page && field >= 0 && field < int(page->fields.size()) ? &page->fields[std::size_t(field)] : nullptr;
    m_was = f ? f->ir : FieldIR();
    m_editable = f && f->editable;
    m_conditions = QStringList{ tr("Always") };
    m_boxes = QStringList{ QString() };

    for (int i = 0; f && i < field; ++i)
    {
        const FieldIR& box = page->fields[std::size_t(i)].ir;

        if (box.kind != "check")
        {
            continue;
        }

        m_conditions << tr("Only if “%1” is ticked").arg(q(box.label));
        m_boxes << q(box.var);
    }

    if (!m_boxes.contains(q(m_was.showIf)))
    {
        m_conditions << q(m_was.showIf);
        m_boxes << q(m_was.showIf);
    }

    revert();

    for (int s = 0; same && m_editable && s < Slots; ++s)
    {
        if (wrong[s].isEmpty())
        {
            continue;
        }

        copy(Slot(s), typed, &m_now);

        if (s == Choices)
        {
            m_choices = lines;
        }

        weigh(Slot(s));
    }

    emit changed();
}

void FieldForm::revert()
{
    m_now = m_was;
    m_choices = options().join(u'\n');
    m_problems.fill(QString());
    emit changed();
}

QString FieldForm::giveUp()
{
    leave();
    const auto wrong = std::find_if(m_problems.cbegin(), m_problems.cend(),
                                    [](const QString& p)
                                    {
                                        return !p.isEmpty();
                                    });
    const QString why = wrong == m_problems.cend() ? QString() : *wrong;

    if (!why.isEmpty())
    {
        revert();
    }

    return why;
}

bool FieldForm::same(const FieldIR& a, const FieldIR& b)
{
    return a.label == b.label && a.var == b.var && a.def == b.def && a.pattern == b.pattern && a.options == b.options &&
           a.required == b.required && a.showIf == b.showIf;
}

// ---- what is typed --------------------------------------------------------------------------------------------------

void FieldForm::copy(Slot slot, const FieldIR& from, FieldIR* to) const
{
    switch (slot)
    {
    case Label:
        to->label = from.label;
        break;
    case Variable:
        to->var = from.var;
        break;
    case Standard:
        to->def = from.def;
        break;
    case Pattern:
        to->pattern = from.pattern;
        break;
    case Choices:
        to->options = from.options;
        to->def = from.def;
        break;
    case Slots:
        break;
    }
}

// Each by itself, so that a problem is said where it is.
void FieldForm::weigh(Slot slot)
{
    FieldIR only = m_was;
    copy(slot, m_now, &only);
    m_problems[slot] = same(only, m_was) ? QString() : m_judge(only);
}

void FieldForm::type(Slot slot, std::string FieldIR::* part, const QString& text)
{
    const std::string now = text.toStdString();

    if (!m_editable || m_now.*part == now)
    {
        return;
    }

    m_now.*part = now;
    m_last = slot;
    weigh(slot);
    emit changed();
}

std::vector<std::string> FieldForm::split(const QString& lines)
{
    std::vector<std::string> out;

    for (const QString& l : lines.split(u'\n'))
    {
        if (!l.trimmed().isEmpty())
        {
            out.push_back(l.trimmed().replace(u'|', u'/').toStdString());
        }
    }

    return out;
}

void FieldForm::setChoices(const QString& lines)
{
    if (!m_editable || lines == m_choices)
    {
        return;
    }

    m_choices = lines;
    m_now.options = split(lines);
    m_now.def = m_was.def;

    if (std::find(m_now.options.begin(), m_now.options.end(), m_now.def) == m_now.options.end())
    {
        m_now.def.clear(); // then it is the first
    }

    m_last = Choices;
    weigh(Choices);
    emit changed();
}

bool FieldForm::leave()
{
    FieldIR good = m_was;
    good.required = m_now.required;
    good.showIf = m_now.showIf;

    for (int s = 0; s < Slots; ++s)
    {
        if (m_problems[s].isEmpty() && (s != Standard || !isChoice()) && (s != Choices || isChoice()))
        {
            copy(Slot(s), m_now, &good);
        }
    }

    return put(good, m_last);
}

bool FieldForm::put(FieldIR next, Slot last)
{
    next.var = q(next.var).toUpper().toStdString(); // as the script has it

    if (!m_editable || same(next, m_was))
    {
        return true;
    }

    const QString why = m_take(next);

    if (why.isEmpty())
    {
        return true;
    }

    m_problems[last] = why;
    emit changed();
    return false;
}

// ---- what is picked -------------------------------------------------------------------------------------------------

QStringList FieldForm::options() const
{
    QStringList out;

    for (const std::string& o : m_was.options)
    {
        out << q(o);
    }

    return out;
}

int FieldForm::option() const
{
    return std::max(0, int(options().indexOf(q(m_was.def))));
}

int FieldForm::condition() const
{
    return std::max(0, int(m_boxes.indexOf(q(m_was.showIf))));
}

// Together with what was typed before it.
void FieldForm::choose(const FieldIR& now)
{
    const FieldIR before = m_now;
    m_now = now;

    if (!leave())
    {
        m_now = before;
    }

    emit changed();
}

void FieldForm::setOption(int i)
{
    if (i < 0 || i >= int(m_was.options.size()) || i == option())
    {
        return;
    }

    FieldIR now = m_now;
    now.def = m_was.options[std::size_t(i)];

    if (m_problems[Choices].isEmpty())
    {
        choose(now);
    }
}

void FieldForm::setOn(bool on)
{
    if (on == this->on())
    {
        return;
    }

    FieldIR now = m_now;
    now.def = on ? "1" : "0";
    choose(now);
}

void FieldForm::setRequired(bool on)
{
    if (on == required())
    {
        return;
    }

    FieldIR now = m_now;
    now.required = on;
    choose(now);
}

void FieldForm::setCondition(int i)
{
    if (i < 0 || i >= m_boxes.size() || i == condition())
    {
        return;
    }

    FieldIR now = m_now;
    now.showIf = m_boxes[i].toStdString();
    choose(now);
}

} // namespace updraft::ide_ui

#include "updraft/ide_ui/PagesDesk.h"

#include "updraft/setup_ui/ScriptField.h"

namespace updraft::ide_ui
{

using setup_ui::ScriptField;
using uds::FieldIR;
using uds::FormSource;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

PagesDesk::PagesDesk(Judge judge, QObject* parent)
    : QObject(parent),
      m_judge(std::move(judge)),
      m_source(std::make_unique<FormSource>("")),
      m_form(
          [this](const FieldIR& f)
          {
              return judged(f);
          },
          [this](const FieldIR& f)
          {
              return take(f);
          }),
      m_session(setup::SetupOptions())
{}

PagesDesk::~PagesDesk() = default;

const FormSource::Page* PagesDesk::at() const
{
    return m_page >= 0 && m_page < int(m_source->pages().size()) ? &m_source->pages()[std::size_t(m_page)] : nullptr;
}

const FormSource::Field* PagesDesk::fieldAt() const
{
    const auto* p = at();
    return p && m_field >= 0 && m_field < int(p->fields.size()) ? &p->fields[std::size_t(m_field)] : nullptr;
}

// ---- from the script ------------------------------------------------------------------------------------------------

void PagesDesk::setScript(const QString& script)
{
    if (script == m_script)
    {
        return;
    }

    m_script = script;
    m_source = std::make_unique<FormSource>(script.toStdString());
    say({});
    fill();
}

int PagesDesk::pageAt(int line) const
{
    const auto& pages = m_source->pages();
    for (std::size_t p = 0; p < pages.size(); ++p)
    {
        if (line >= pages[p].first && line <= pages[p].last)
        {
            return int(p);
        }
    }

    return -1;
}

void PagesDesk::showLine(int line)
{
    const int page = pageAt(line);

    if (page < 0)
    {
        return;
    }

    letGo();

    if (page != m_page)
    {
        m_field = 0;
    }

    m_page = page;

    const auto& fields = at()->fields;
    for (std::size_t f = 0; f < fields.size(); ++f)
    {
        if (fields[f].line == line)
        {
            m_field = int(f);
        }
    }

    fill();
}

void PagesDesk::fill()
{
    m_page = qBound(-1, m_page < 0 ? 0 : m_page, int(m_source->pages().size()) - 1);
    m_field = count() == 0 ? -1 : qBound(0, m_field, count() - 1);
    const bool samePage = m_page == m_shownPage, sameField = samePage && m_field == m_shownField;

    if (!samePage || m_titleProblem.isEmpty())
    {
        m_title = at() ? q(at()->title) : QString();
        m_titleProblem.clear();
    }

    m_shownPage = m_page;
    m_shownField = m_field;
    m_form.show(at(), m_field, sameField);
    draw();
    emit filled();
    emit typed();
}

// The rows are made again only when they look different: a click may be on one of them.
void PagesDesk::draw()
{
    std::vector<FormSource::Field> now = at() ? at()->fields : std::vector<FormSource::Field>();

    for (FormSource::Field& f : now)
    {
        f.ir.label = m_source->shown(f.ir.label);
        f.ir.def = m_source->shown(f.ir.def);
        f.ir.pattern.clear();
        f.line = 0;
    }

    const auto alike = [](const FormSource::Field& a, const FormSource::Field& b)
    {
        return a.editable == b.editable && a.ir.kind == b.ir.kind && a.ir.var == b.ir.var && a.ir.label == b.ir.label &&
               a.ir.def == b.ir.def && a.ir.options == b.ir.options && a.ir.required == b.ir.required &&
               a.ir.showIf == b.ir.showIf;
    };

    if (std::equal(now.begin(), now.end(), m_drawn.begin(), m_drawn.end(), alike))
    {
        return;
    }

    const QVariantList old = std::exchange(m_rows, {});

    for (const FormSource::Field& f : now)
    {
        QStringList notes, name{ tr("%1: %2").arg(FieldForm::kindName(f.ir.kind), q(f.ir.label)) };

        if (!f.ir.showIf.empty())
        {
            notes << tr("Only if %1 is ticked").arg(q(f.ir.showIf));
        }

        if (!f.editable)
        {
            notes << tr("Edit in the script");
        }

        if (f.ir.required)
        {
            name << tr("required");
        }

        m_rows << QVariantMap
        {
            {
                "entry",
                QVariant::fromValue<QObject*>(new ScriptField(m_session, f.ir, this))
            },
            {
                "note",
                notes.join(QStringLiteral(" · "))
            },
            {
                "name",
                (name + notes).join(QStringLiteral(", "))
            }
        };
    }

    m_drawn = std::move(now);
    emit redrawn();

    for (const QVariant& row : old)
    {
        row.toMap().value("entry").value<QObject*>()->deleteLater();
    }
}

QStringList PagesDesk::titles() const
{
    QStringList out;

    for (const auto& p : m_source->pages())
    {
        out << (p.title.empty() ? q(p.id) : q(m_source->shown(p.title)));
    }

    return out;
}

QString PagesDesk::program() const
{
    const QString name = q(m_source->programName());
    return name.isEmpty() ? tr("Setup") : tr("%1 Setup").arg(name);
}

QString PagesDesk::heading() const
{
    return at() ? q(m_source->shown(at()->title)) : QString();
}

// ---- what may be done -----------------------------------------------------------------------------------------------

QString PagesDesk::whyByHand() const
{
    return fieldAt() && fieldAt()->editable ? QString() : tr("Change this one in the script.");
}

QString PagesDesk::whyNotUp() const
{
    return !whyByHand().isEmpty() ? whyByHand() : m_field == 0 ? tr("It is the first") : QString();
}

QString PagesDesk::whyNotDown() const
{
    return !whyByHand().isEmpty() ? whyByHand() : m_field + 1 >= count() ? tr("It is the last") : QString();
}

QString PagesDesk::whyNotRemove() const
{
    return !whyByHand().isEmpty() ? whyByHand()
           : count() < 2          ? tr("A page needs a field. Remove the page instead.")
                                  : QString();
}

// ---- to the script --------------------------------------------------------------------------------------------------

void PagesDesk::say(const QString& why)
{
    m_said = why;
    emit typed();
}

// The script comes back through setScript() while `changed` is emitted.
bool PagesDesk::ask(const FormSource::Change& change)
{
    const QString why = m_judge(change);
    say(why);

    if (!why.isEmpty())
    {
        return false;
    }

    emit changed(change.edits);

    if (fieldAt())
    {
        emit lineWanted(fieldAt()->line);
    }

    return true;
}

QString PagesDesk::take(const FieldIR& f)
{
    const auto c = m_source->change(m_page, m_field, f);

    const QString why = m_judge(c);
    if (!why.isEmpty())
    {
        return why;
    }

    say({});
    emit changed(c.edits);
    return {};
}

void PagesDesk::commit()
{
    leaveTitle();
    m_form.leave();
}

void PagesDesk::letGo()
{
    leaveTitle();
    QString why = m_form.giveUp();

    if (!m_titleProblem.isEmpty())
    {
        why = m_titleProblem;
    }

    m_titleProblem.clear();
    m_title = at() ? q(at()->title) : QString();
    say(why.isEmpty() ? QString() : tr("Left as it was: %1").arg(why));
}

void PagesDesk::setTitle(const QString& t)
{
    if (t == m_title || !editable())
    {
        return;
    }

    m_title = t;
    m_titleProblem = t.toStdString() == at()->title ? QString() : m_judge(m_source->retitle(m_page, t.toStdString()));
    emit typed();
}

void PagesDesk::leaveTitle()
{
    if (!editable() || !m_titleProblem.isEmpty() || m_title.toStdString() == at()->title)
    {
        return;
    }

    ask(m_source->retitle(m_page, m_title.toStdString()));
}

// ---- pages and fields -----------------------------------------------------------------------------------------------

void PagesDesk::showPage(int page)
{
    if (page < 0 || page >= int(m_source->pages().size()))
    {
        return;
    }

    letGo();

    if (page != m_page)
    {
        m_field = 0;
    }

    m_page = page;
    fill();
    emit lineWanted(at()->first);
}

void PagesDesk::addPage()
{
    letGo();
    const auto c = m_source->addPage("Options");

    if (!c.ok())
    {
        say(q(c.error));
        return;
    }

    int place = 0; // after the pages in front of it

    for (const auto& p : m_source->pages())
    {
        place += p.first < c.edits.back().line;
    }

    m_page = place;
    m_field = 0;
    ask(c);
}

void PagesDesk::removePage()
{
    letGo();
    m_field = 0;
    ask(m_source->removePage(m_page));
}

void PagesDesk::addField(const QString& kind)
{
    if (!editable())
    {
        return;
    }

    letGo();
    const int before = m_field;
    m_field = count();

    if (ask(m_source->addField(m_page, kind.toStdString())))
    {
        emit fieldAdded();
    }
    else
    {
        m_field = before;
    }
}

void PagesDesk::pick(int field)
{
    if (field < 0 || field >= count() || field == m_field)
    {
        return;
    }

    letGo();
    m_field = field;
    fill();
    emit lineWanted(fieldAt()->line);
}

// One place after the other, as each may be refused, and then as one change.
void PagesDesk::moveTo(int field)
{
    if (field < 0 || field >= count() || field == m_field || !whyByHand().isEmpty())
    {
        return;
    }

    letGo();
    const std::string before = m_script.toStdString();
    std::string text = before;

    const int by = field < m_field ? -1 : 1;
    for (int f = m_field; f != field; f += by)
    {
        const FormSource now(text);
        const auto c = now.move(m_page, f, by);

        if (!c.ok())
        {
            say(q(c.error));
            return;
        }

        text = FormSource::apply(text, c.edits);
    }

    FormSource::Change all;

    const QStringList was = m_script.split(u'\n'), is = q(text).split(u'\n');
    for (int i = 0; i < was.size(); ++i)
    {
        if (was[i] != is[i])
        {
            all.edits.push_back({ i + 1, { is[i].toStdString() } });
        }
    }

    const int from = std::exchange(m_field, field);
    m_shownField = field;

    if (!ask(all))
    {
        m_field = m_shownField = from;
    }
}

void PagesDesk::remove()
{
    if (!whyNotRemove().isEmpty())
    {
        return;
    }

    m_form.revert();
    const auto c = m_source->removeField(m_page, m_field);
    const int from = m_field;
    m_field = qMin(m_field, count() - 2);
    m_shownField = -1;

    if (!ask(c))
    {
        m_field = m_shownField = from;
    }
}

} // namespace updraft::ide_ui

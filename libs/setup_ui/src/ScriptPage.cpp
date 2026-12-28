#include "updraft/setup_ui/ScriptPage.h"

#include "updraft/setup_ui/SetupWords.h"

namespace updraft::setup_ui
{

ScriptPage::ScriptPage(setup::SetupSession& session, const uds::PageIR& page, ActivityLog* log, const Pick& pick,
                       QObject* parent)
    : SetupPage(Script, parent),
      m_session(session),
      m_page(page),
      m_pick(pick)
{
    for (const uds::FieldIR& f : m_page.fields)
    {
        m_fields << new ScriptField(session, f, this);
        connect(m_fields.last(), &ScriptField::edited, this, &ScriptPage::edited);
    }

    show();
    m_pause.setSingleShot(true);
    m_pause.setInterval(300);

    const auto onTimeout = [this]
    {
        if (!busy() && fault().isEmpty())
        {
            accepted();
            emit changed();
        }
    };

    connect(&m_pause, &QTimer::timeout, this, onTimeout);

    const uds::ActivationIR& activation = session.activation();
    if (!activation.enabled() ||
        SetupWords::q(activation.page).compare(SetupWords::q(page.id), Qt::CaseInsensitive) != 0)
    {
        return;
    }

    m_key = std::make_unique<KeyCheck>(session, log);

    const auto onChanged = [this]
    {
        lock(m_key->running());
        emit changed();
    };

    connect(m_key.get(), &KeyCheck::changed, this, onChanged);
    connect(m_key.get(), &KeyCheck::approved, this, &ScriptPage::left);
}

QString ScriptPage::title() const
{
    return SetupWords::script(m_session, m_page.title);
}

// What is approved is the key that was sent, so nothing changes until the answer is there.
void ScriptPage::lock(bool locked)
{
    for (ScriptField* f : std::as_const(m_fields))
    {
        f->setLocked(locked);
    }
}

QString ScriptPage::fault() const
{
    for (const ScriptField* f : m_fields)
    {
        if (const QString why = f->fault(); !why.isEmpty())
        {
            return why;
        }
    }

    return {};
}

QString ScriptPage::why() const
{
    return busy() ? m_key->status() : fault();
}

ScriptField* ScriptPage::field(const QString& var) const
{
    for (ScriptField* f : m_fields)
    {
        if (f->var() == var)
        {
            return f;
        }
    }

    return nullptr;
}

bool ScriptPage::applies(const ScriptField& f) const
{
    const ScriptField* box = f.dependsOn().isEmpty() ? nullptr : field(f.dependsOn());

    return !box || (box->on() && applies(*box));
}

void ScriptPage::show()
{
    for (ScriptField* f : std::as_const(m_fields))
    {
        f->setShown(applies(*f));
    }
}

void ScriptPage::edited()
{
    m_problem.clear();

    if (m_key)
    {
        m_key->forget();
    }

    show();
    m_pause.start();
    emit changed();
}

void ScriptPage::enter()
{
    for (ScriptField* f : std::as_const(m_fields))
    {
        f->expandDefault(); // the folder may be another one by now
    }

    emit changed();
}

bool ScriptPage::accepted()
{
    for (const ScriptField* f : std::as_const(m_fields))
    {
        m_session.setAnswer(f->var().toStdString(), f->answer());
    }

    std::string why;
    const bool ok = m_session.checkPage(m_page, &why);

    m_problem = ok ? QString() : SetupWords::q(why);
    return ok;
}

bool ScriptPage::leave()
{
    if (busy())
    {
        return false;
    }

    m_pause.stop();

    for (ScriptField* f : std::as_const(m_fields))
    {
        f->touch();
    }

    const bool ok = fault().isEmpty() && accepted();

    emit changed();

    if (!ok || !m_key || !m_session.activationPending())
    {
        return ok;
    }

    m_key->start(); // left() follows once the key is approved
    return false;
}

void ScriptPage::browse(ScriptField* field)
{
    if (!field || busy())
    {
        return;
    }

    if (const QString chosen = m_pick(field->text()); !chosen.isEmpty())
    {
        field->setText(chosen);
    }
}

} // namespace updraft::setup_ui

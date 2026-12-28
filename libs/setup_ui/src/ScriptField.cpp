#include "updraft/setup_ui/ScriptField.h"

#include "updraft/setup_ui/SetupWords.h"

#include <QCoreApplication>

namespace updraft::setup_ui
{

ScriptField::ScriptField(const setup::SetupSession& session, const uds::FieldIR& ir, QObject* parent)
    : QObject(parent),
      m_session(session),
      m_ir(ir),
      m_kind(kindOf(ir.kind)),
      m_label(SetupWords::script(session, ir.label)),
      m_text(SetupWords::q(ir.def))
{
    for (const std::string& o : ir.options)
    {
        m_options << SetupWords::q(o);
    }

    if (m_kind == Combo && !m_options.contains(m_text))
    {
        m_text = m_options.value(0); // a list always has one chosen
    }

    if (m_kind == Radio && !m_options.contains(m_text))
    {
        m_text.clear();
    }

    if (m_kind == Check)
    {
        std::string normal;

        m_text = uds::validateField(
        {
            .kind = "check"
        }, ir.def, &normal, nullptr) ? SetupWords::q(normal)
                                                                                   : QStringLiteral("0");
    }

    judge();
}

ScriptField::Kind ScriptField::kindOf(const std::string& name)
{
    return name == "check" ? Check : name == "dir" ? Dir : name == "combo" ? Combo : name == "radio" ? Radio : Text;
}

// An untouched default is the script's own text and expanded at install time; anything typed is taken as it is.
std::string ScriptField::raw() const
{
    if (m_kind != Text && m_kind != Dir)
    {
        return m_text.toStdString();
    }

    return !m_edited && m_ir.def.find('$') != std::string::npos ? m_ir.def : m_text.trimmed().toStdString();
}

void ScriptField::judge()
{
    // the validator's fixed sentences, which have translations
    [[maybe_unused]] static const char* known[] =
    {
        QT_TRANSLATE_NOOP("QObject", "is required"), QT_TRANSLATE_NOOP("QObject", "must be ticked"),
        QT_TRANSLATE_NOOP("QObject", "contains a control character")
    };

    std::string why;

    m_why = uds::validateField(m_ir, raw(), &m_normal, &why) ? QString()
                                                             : QCoreApplication::translate("QObject", why.c_str());
}

QString ScriptField::fault() const
{
    if (!m_shown || m_why.isEmpty())
    {
        return {};
    }

    QString name = m_label.trimmed();

    if (name.endsWith(u':'))
    {
        name.chop(1);
    }

    return name + u' ' + m_why;
}

QString ScriptField::hint() const
{
    return !m_touched && m_ir.required && m_kind != Check && m_text.isEmpty() ? QObject::tr("Required") : QString();
}

std::string ScriptField::answer() const
{
    return m_shown ? m_normal : m_ir.def;
}

void ScriptField::setText(const QString& text)
{
    if (m_locked || text == m_text)
    {
        return;
    }

    m_text = text;
    m_edited = m_touched = true;
    judge();
    emit changed();
    emit edited();
}

void ScriptField::setShown(bool shown)
{
    if (shown == m_shown)
    {
        return;
    }

    m_shown = shown;
    emit changed();
}

void ScriptField::expandDefault()
{
    if (m_edited || (m_kind != Text && m_kind != Dir) || m_ir.def.find('$') == std::string::npos)
    {
        return;
    }

    m_text = SetupWords::q(m_session.expand(m_ir.def));
    emit changed();
}

void ScriptField::touch()
{
    if (m_touched)
    {
        return;
    }

    m_touched = true;
    emit changed();
}

} // namespace updraft::setup_ui

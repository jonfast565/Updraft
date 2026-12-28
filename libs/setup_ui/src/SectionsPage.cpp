#include "updraft/setup_ui/SectionsPage.h"

#include "updraft/qt_convert/QtText.h"
#include "updraft/setup_ui/SectionChoice.h"

namespace updraft::setup_ui
{

SectionsPage::SectionsPage(setup::SetupSession& session, const SetupWords& says, QObject* parent)
    : SetupPage(Sections, parent),
      m_session(session),
      m_says(says)
{
    const bool modify = says.mode() == Mode::Modify;
    const QStringList installed = QtText::fromStd(session.installedSections());
    for (const uds::SectionIR& s : session.program().sections)
    {
        const QString key = SetupWords::q(s.id.empty() ? s.name : s.id);
        const QString why = SetupWords::q(session.whyNotSection(s.id));
        const bool on = s.required || !why.isEmpty()
                            ? s.required
                            : (modify ? installed.contains(key, Qt::CaseInsensitive) : !s.optional);
        const QString note = !why.isEmpty() ? why
                             : s.required   ? QObject::tr("Always installed")
                             : modify && on ? QObject::tr("Installed")
                                            : QString();

        m_choices << new SectionChoice(key, SetupWords::script(session, s.name), note, s.required || !why.isEmpty(), on,
                                       this);
    }
}

SectionChoice* SectionsPage::choice(const QString& key) const
{
    for (SectionChoice* c : m_choices)
    {
        if (c->key == key)
        {
            return c;
        }
    }

    return nullptr;
}

bool SectionsPage::leave()
{
    std::vector<std::string> keys;

    for (const SectionChoice* c : std::as_const(m_choices))
    {
        if (c->on())
        {
            keys.push_back(c->key.toStdString());
        }
    }

    m_session.setSections(keys);
    return true;
}

} // namespace updraft::setup_ui

#include "updraft/fleet_ui/MachineAboutDialog.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSet>

namespace updraft::fleet_ui {

using fleet::MachineTags;

MachineAboutDialog::MachineAboutDialog(const QJsonArray &machines, const QStringList &known, QWidget *parent)
    : QDialog(parent), m_machines(machines), m_tags(nullptr), m_problem(DialogParts::callout())
{
    setModal(true);
    setMinimumWidth(420);
    m_problem->setAccessibleName(QStringLiteral("Problem"));
    const bool one = machines.size() == 1;
    setWindowTitle(one ? MachinesModel::displayName(machines[0].toObject()) : QStringLiteral("Tags of %1 machines").arg(machines.size()));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    if (one) buildOne(form, known);
    else buildSeveral(form, known);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &MachineAboutDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addWidget(buttons);
}

void MachineAboutDialog::buildOne(QFormLayout *form, const QStringList &known)
{
    const QJsonObject m = m_machines[0].toObject();
    m_tags = new PickList(QStringLiteral("Tags"));
    m_tags->offer(known);
    m_tags->setText(tagsOf(m_machines).join(u' '));
    m_note = new QPlainTextEdit(m.value(u"note").toString());
    m_note->setAccessibleName(QStringLiteral("Note"));
    m_note->setTabChangesFocus(true);
    m_note->setMaximumHeight(110);
    form->addRow(QStringLiteral("Tags"), ui_style::InfoBubble::beside(m_tags, QStringLiteral("tags"),
        QStringLiteral("Tags and notes are kept on the fleet server. The machine never sees them. Lower-case letters, digits, '.', '_' and '-'.\n\n"
                       "Rules and conditions can ask for a tag: tag.lab.set == true."), true));
    form->addRow(QStringLiteral("Note"), m_note);
}

void MachineAboutDialog::buildSeveral(QFormLayout *form, const QStringList &known)
{
    m_tags = new PickList(QStringLiteral("Tags to add"));
    m_removed = new PickList(QStringLiteral("Tags to remove"));
    m_tags->offer(known);
    m_removed->offer(tagsOf(m_machines));
    form->addRow(QStringLiteral("Add"), m_tags);
    form->addRow(QStringLiteral("Remove"), m_removed);
}

QStringList MachineAboutDialog::tagsOf(const QJsonArray &machines)
{
    QSet<QString> seen;
    for (const QJsonValue &m : machines)
        for (const QJsonValue &t : m.toObject().value(u"tags").toArray()) seen.insert(t.toString());
    QStringList out(seen.begin(), seen.end());
    out.sort();
    return out;
}

QStringList MachineAboutDialog::tidied(const PickList *list)
{
    QStringList out;
    for (const QString &t : list->chosen()) out << QString::fromStdString(MachineTags::tidy(t.toStdString()));
    out.removeDuplicates();
    return out;
}

QString MachineAboutDialog::whyNot() const
{
    const QStringList tags = tidied(m_tags), removed = m_removed ? tidied(m_removed) : QStringList();
    for (const QString &t : tags + removed)
        if (!MachineTags::valid(t.toStdString())) return QStringLiteral("“%1”: %2.").arg(t, QString::fromLatin1(MachineTags::kTagRule));
    if (tags.size() > qsizetype(MachineTags::kMaxTags)) return QStringLiteral("At most %1 tags.").arg(MachineTags::kMaxTags);
    if (m_note && !MachineTags::validNote(m_note->toPlainText().toStdString())) return QStringLiteral("The note is longer than %1 characters.").arg(MachineTags::kMaxNoteChars);
    if (m_removed && tags.isEmpty() && removed.isEmpty()) return QStringLiteral("Choose a tag to add or remove.");
    return {};
}

void MachineAboutDialog::accept()
{
    const QString why = whyNot();
    DialogParts::say(m_problem, why);
    if (why.isEmpty()) QDialog::accept();
}

QByteArray MachineAboutDialog::method() const { return m_removed ? "POST" : "PUT"; }

QString MachineAboutDialog::path() const
{
    return m_removed ? QStringLiteral("/admin/tags") : QStringLiteral("/admin/machines/%1/about").arg(m_machines[0].toObject().value(u"id").toString());
}

QJsonObject MachineAboutDialog::body() const
{
    if (!m_removed) return {{"tags", QJsonArray::fromStringList(tidied(m_tags))}, {"note", m_note->toPlainText().trimmed()}};
    QJsonArray ids;
    for (const QJsonValue &m : m_machines) ids << m.toObject().value(u"id");
    return {{"machines", ids}, {"add", QJsonArray::fromStringList(tidied(m_tags))}, {"remove", QJsonArray::fromStringList(tidied(m_removed))}};
}

} // namespace updraft::fleet_ui

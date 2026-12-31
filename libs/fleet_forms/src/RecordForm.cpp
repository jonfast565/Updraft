#include "updraft/fleet_forms/RecordForm.h"

#include "updraft/base/Fs.h"
#include "updraft/ui_style/Theme.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

RecordForm::RecordForm(const QString& what, QObject* parent)
    : SendForm(parent),
      m_rows({ "text", "line", "tone" }),
      m_open(
          [what]
          {
              return QFileDialog::getOpenFileName(nullptr, what, {}, what + QStringLiteral(" (*.json)"));
          }),
      m_save(
          [what]
          {
              return QFileDialog::getSaveFileName(nullptr, what, {}, what + QStringLiteral(" (*.json)"));
          })
{}

// What is not filled in yet is no mistake: it is asked for, and not marked at its field.
QList<RecordForm::Fault> RecordForm::faults(int index) const
{
    QList<Fault> out;

    for (const fleet::FieldProblem& p : check(index))
    {
        const QString field = QString::fromStdString(p.field);
        const QString value = valueOf(index, field);
        out << Fault
        {
            field,
            problemText(field, value, QString::fromStdString(p.text)),
            value.isEmpty()
        };
    }

    return out;
}

QString RecordForm::problemText(const QString&, const QString&, const QString& text) const
{
    return text.left(1).toUpper() + text.mid(1) + u'.';
}

QString RecordForm::line(const Fault& f) const
{
    QString label = labels().value(f.field).toString();

    if (label.isEmpty())
    {
        label = labels().value(f.field.section(u'.', 0, 0)).toString();
    }

    return f.missing ? tr("Fill in: %1").arg(label) : QStringLiteral("%1: %2").arg(label, f.text);
}

QString RecordForm::problem() const
{
    const QList<Row> rows = list();

    if (rows.isEmpty())
    {
        return tr("Add an entry, or open a file.");
    }

    for (int i = 0; i < rows.size(); ++i)
    {
        if (const auto wrong = faults(i); !wrong.isEmpty())
        {
            return rows.size() == 1 ? line(wrong[0]) : QStringLiteral("%1. %2").arg(rows[i].title, line(wrong[0]));
        }
    }

    return {};
}

QVariantMap RecordForm::problems() const
{
    QVariantMap out;

    const int at = m_rows.rowOf(record());
    for (const Fault& f : at < 0 || at >= count() ? QList<Fault>() : faults(at))
    {
        if (!f.missing && !out.contains(f.field))
        {
            out.insert(f.field, f.text);
        }
    }

    return out;
}

void RecordForm::refresh()
{
    QList<QVariantMap> rows;

    const QList<Row> all = list();
    for (int i = 0; i < all.size(); ++i)
    {
        auto wrong = faults(i);

        const auto matches = [](const Fault& f)
        {
            return !f.missing;
        };

        std::stable_partition(wrong.begin(), wrong.end(), matches);

        const Tone tone = wrong.isEmpty() ? Tone::Neutral : wrong[0].missing ? Tone::Warning : Tone::Danger;
        rows << QVariantMap
        {
            {
                "key",
                all[i].key
            },
            {
                "text",
                all[i].title
            },
            {
                "line",
                wrong.isEmpty() ? all[i].summary : line(wrong[0])
            },
            {
                "tone",
                int(tone)
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

void RecordForm::say(const QString& note, bool bad)
{
    m_note = note;
    m_noteBad = bad;
}

void RecordForm::touched()
{
    say({});
    m_undoable = false;
}

void RecordForm::set(const QString& field, const QVariant& value)
{
    if (record().isEmpty() || values().value(field) == value)
    {
        return;
    }

    touched();
    put(field, value);
    refresh();
}

void RecordForm::choose(const QString& record)
{
    pick(record.toInt());
    refresh();
}

void RecordForm::add()
{
    if (!whyNotAdd().isEmpty())
    {
        return;
    }

    touched();
    addNew();
    refresh();
}

void RecordForm::duplicate()
{
    if (record().isEmpty() || !whyNotAdd().isEmpty())
    {
        return;
    }

    touched();
    addCopy();
    refresh();
}

void RecordForm::remove()
{
    const int at = m_rows.rowOf(record());

    if (at < 0)
    {
        return;
    }

    say(tr("Removed %1.").arg(list()[at].title));
    drop();
    m_undoable = true;
    refresh();
}

void RecordForm::undo()
{
    if (!m_undoable)
    {
        return;
    }

    touched();
    takeBack();
    refresh();
}

void RecordForm::open()
{
    if (const QString path = m_open(); !path.isEmpty())
    {
        openFile(path);
    }
}

void RecordForm::openFile(const QString& path)
{
    const QString why = read(path);
    const QString name = QFileInfo(path).fileName();

    say(why.isEmpty() ? tr("Opened %1.").arg(name) : tr("%1 was not opened: %2.").arg(name, why), !why.isEmpty());
    m_undoable = m_undoable || why.isEmpty();
    refresh();
}

void RecordForm::save()
{
    if (!problem().isEmpty())
    {
        return;
    }

    if (const QString path = m_save(); !path.isEmpty())
    {
        saveFile(path);
    }
}

// Private: an answer file may hold a password.
void RecordForm::saveFile(const QString& path)
{
    std::string why;
    const bool ok =
        problem().isEmpty() && base::Fs::writeFileAtomic(path.toStdString(), text(), base::Fs::Access::Private, &why);

    say(ok ? tr("Saved, readable only by you.")
           : tr("Not saved: %1.").arg(why.empty() ? problem() : QString::fromStdString(why)),
        !ok);
    emit changed();
}

QString RecordForm::nextName(const QString& name, const QStringList& taken)
{
    static const QRegularExpression number(QStringLiteral("(\\d{1,8})$"));
    const auto match = number.match(name);

    if (name.isEmpty())
    {
        return {};
    }

    const QString stem = match.hasMatch() ? name.left(match.capturedStart()) : name + u'-';
    const int width = match.hasMatch() ? int(match.capturedLength()) : 1;
    for (int n = match.hasMatch() ? match.captured().toInt() + 1 : 2;; ++n)
    {
        if (const QString next = stem + QStringLiteral("%1").arg(n, width, 10, QChar(u'0')); !taken.contains(next))
        {
            return next;
        }
    }
}

} // namespace updraft::fleet_ui

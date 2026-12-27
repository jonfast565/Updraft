#include "updraft/settings_ui/SettingForm.h"

#include "updraft/base/Fs.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui_style/Theme.h"

#include <QFileDialog>
#include <QFileInfo>

namespace updraft::settings_ui
{

using base::Json;
using settings::LocalSettings;
using settings::SettingCheck;
using settings::SettingEditor;
using ui_style::Tone;
using Type = SettingsSchema::Type;

namespace
{

constexpr std::size_t kMaxFile = 1024 * 1024;

} // namespace

QString SettingForm::q(const std::string& s)
{
    return QString::fromStdString(s);
}

QStringList SettingForm::list(const std::vector<std::string>& all)
{
    QStringList out;

    for (const std::string& s : all)
    {
        out << q(s);
    }

    return out;
}

SettingForm::SettingForm(QObject* parent, For whom)
    : QObject(parent),
      m_whom(whom),
      m_names(
          [this](const QString& one)
          {
              return m_editor.entry() ? q(SettingCheck::text(m_editor.entry()->path, one.toStdString())) : QString();
          }),
      m_entries({ "text", "line", "tone" }),
      m_parts({ "label", "kind", "text", "problem", "hint", "options", "option", "file" }),
      m_pick(
          [](Look look)
          {
              return look == AFolder ? QFileDialog::getExistingDirectory(nullptr, tr("Choose folder"))
                                     : QFileDialog::getOpenFileName(nullptr, tr("Choose file"));
          })
{
    const auto onChanged = [this]
    {
        std::vector<std::string> names;

        for (const QString& n : m_names.chosen())
        {
            names.push_back(n.toStdString());
        }

        m_editor.setNames(std::move(names));
        emit changed();
    };

    connect(&m_names, &PickModel::changed, this, onChanged);
}

void SettingForm::begin(const SettingsSchema::Entry& entry, const Json& now, const QString& where,
                        const QStringList& offers, Save save)
{
    const SettingEditor editor(entry, now);
    m_editor = editor;
    m_where = where;
    m_offers = offers;
    m_save = std::move(save);
    m_busy = false;
    m_refused.clear();
    m_known.clear();
    m_file.clear();
    m_fileProblem.clear();
    m_loadProblem.clear();
    m_text = q(editor.text());
    offerNames();
    m_names.choose(list(editor.names()));
    showParts();
    emit changed();
    emit asked();
}

void SettingForm::offerNames()
{
    const auto* entry = m_editor.entry();
    QStringList all =
        entry && entry->type == Type::Texts ? list(SettingCheck::known(*entry)) + m_offers + known() : QStringList();
    all.removeDuplicates();
    m_names.offer(all);
}

void SettingForm::know(const QMap<QString, QStringList>& answers)
{
    if (!m_save)
    {
        return;
    }

    m_known = answers;
    offerNames();
    showParts();
    emit changed();
}

void SettingForm::answer(const QString& why)
{
    if (!m_busy)
    {
        return;
    }

    m_busy = false;
    m_refused = why;

    if (why.isEmpty())
    {
        return close();
    }

    emit changed();
}

void SettingForm::close()
{
    m_save = {};
    m_busy = false;

    if (m_editor.kind() == SettingEditor::Kind::Secret)
    {
        m_text.clear();
        m_editor.setText({});
    } // it isn't kept any longer than needed

    emit finished();
}

QString SettingForm::title() const
{
    if (!m_editor.entry())
    {
        return {};
    }

    const auto words = SettingName::of(m_editor.entry()->path);
    return words.section + QStringLiteral(": ") + words.name;
}

QString SettingForm::hint() const
{
    if (m_whom == ThisComputer && path() == u"self_service.services")
    {
        return {}; // they are listed
    }

    return q(m_editor.hint());
}

int SettingForm::look() const
{
    if (m_whom == Fleet || !m_editor.entry())
    {
        return Typed; // a path on another machine
    }

    switch (LocalSettings::look(m_editor.entry()->path))
    {
    case LocalSettings::Look::File:
        return AFile;
    case LocalSettings::Look::Folder:
        return AFolder;
    case LocalSettings::Look::No:
        break;
    }

    return Typed;
}

QStringList SettingForm::options() const
{
    if (m_whom == Fleet)
    {
        return list(m_editor.options());
    }

    QStringList words = list(m_editor.optionWords());

    const QStringList raw = list(m_editor.options());
    const QStringList here = known();
    if (!here.isEmpty())
    {
        for (qsizetype i = 0; i < words.size(); ++i)
        {
            if (!here.contains(raw[i]))
            {
                words[i] = tr("%1 (not on this computer)").arg(words[i]);
            }
        }
    }

    return words;
}

void SettingForm::touched()
{
    m_refused.clear();
    emit changed();
}

void SettingForm::setText(const QString& text)
{
    if (text == m_text)
    {
        return;
    }

    m_text = text;
    m_editor.setText(text.toStdString());
    touched();
}

void SettingForm::setOption(int option)
{
    if (option == m_editor.option())
    {
        return;
    }

    m_editor.setOption(option);
    touched();
}

QString SettingForm::problem() const
{
    return m_fileProblem.isEmpty() ? q(m_editor.problem()) : m_fileProblem;
}

QString SettingForm::entryKind() const
{
    return m_editor.shape() ? q(m_editor.shape()->entry) : QString();
}

QString SettingForm::kept() const
{
    const std::string more = m_editor.kept();
    return more.empty() ? QString() : tr("Also set, and kept as it is: %1").arg(q(more));
}

void SettingForm::showParts()
{
    static const QHash<int, Tone> tones
    {
        {
            int(SettingEditor::State::Good),
            Tone::Neutral
        },
        {
            int(SettingEditor::State::Open),
            Tone::Warning
        },
        {
            int(SettingEditor::State::Wrong),
            Tone::Danger
        }
    };

    QList<QVariantMap> rows;
    QList<QVariantMap> fields;

    for (const auto& r : m_editor.rows())
    {
        rows << QVariantMap
        {
            {
                "key",
                QString::number(r.id)
            },
            {
                "text",
                q(r.text)
            },
            {
                "line",
                q(r.line)
            },
            {
                "tone",
                int(tones.value(int(r.state)))
            }
        };
    }

    for (const auto& f : m_editor.fields())
    {
        const QString key = q(f.key);
        const QStringList options = f.kind == Part::Text ? m_known.value(key) : list(f.choices);
        const QString hint = f.set ? tr("Set. What you type takes its place.") : q(f.hint);
        fields << QVariantMap
        {
            {
                "key",
                key
            },
            {
                "label",
                q(f.label)
            },
            {
                "kind",
                int(f.kind)
            },
            {
                "text",
                q(f.text)
            },
            {
                "problem",
                q(f.problem)
            },
            {
                "hint",
                hint
            },
            {
                "options",
                options
            },
            {
                "option",
                f.choice
            },
            {
                "file",
                f.file && m_whom == ThisComputer
            }
        };
    }

    m_entries.put(rows);
    m_parts.put(fields);
}

void SettingForm::setPart(const QString& key, const QString& text)
{
    m_loadProblem.clear();

    if (!m_editor.setPart(key.toStdString(), text.toStdString()))
    {
        return;
    }

    showParts();
    touched();
}

void SettingForm::setDay(const QString& key, const QString& day, bool on)
{
    if (!m_editor.setDay(key.toStdString(), day.toStdString(), on))
    {
        return;
    }

    showParts();
    touched();
}

void SettingForm::choose(const QString& entry)
{
    m_editor.choose(entry.toInt());
    showParts();
    emit changed();
}

void SettingForm::add()
{
    if (!m_editor.add())
    {
        return;
    }

    showParts();
    touched();
}

void SettingForm::remove()
{
    if (!m_editor.remove())
    {
        return;
    }

    showParts();
    touched();
}

void SettingForm::browse()
{
    const bool content = m_editor.kind() == SettingEditor::Kind::File;
    const QString chosen = m_pick(content ? AFile : Look(look()));

    if (chosen.isEmpty())
    {
        return;
    }

    if (!content)
    {
        return setText(chosen);
    }

    std::string why;
    const auto text = base::Fs::readFile(chosen.toStdString(), kMaxFile, &why);
    m_fileProblem = text ? q(m_editor.take(*text)) : q(why);
    m_file = m_fileProblem.isEmpty() ? QFileInfo(chosen).fileName() : QString();
    touched();
}

void SettingForm::browsePart(const QString& key)
{
    if (const QString chosen = m_pick(AFile); !chosen.isEmpty())
    {
        setPart(key, chosen);
    }
}

// What is wrong with the text is said at the field, as if it had been typed.
void SettingForm::loadPart(const QString& key)
{
    const QString chosen = m_pick(AFile);

    if (chosen.isEmpty())
    {
        return;
    }

    std::string why;
    const auto text = base::Fs::readFile(chosen.toStdString(), kMaxFile, &why);
    m_loadProblem = text ? QString() : q(why);

    if (!text)
    {
        return touched();
    }

    if (!m_editor.setPart(key.toStdString(), *text))
    {
        return;
    }

    showParts();
    touched();
}

QString SettingForm::whyNot() const
{
    if (!m_editor.entry())
    {
        return {};
    }

    return m_busy ? tr("Saving") : !m_loadProblem.isEmpty() ? m_loadProblem : q(m_editor.whyNot());
}

void SettingForm::save()
{
    const Json json = value();

    if (json.isNull() || !m_save)
    {
        return;
    }

    m_busy = true;
    emit changed();
    m_save(json);
}

} // namespace updraft::settings_ui

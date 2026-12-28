#include "updraft/fleet_ui/PublishingForm.h"

#include "updraft/keys/KeyRing.h"
#include "updraft/packager_ui/PathPicker.h"

namespace updraft::fleet_ui
{

using keys::KeyRing;
using packager_ui::PathPicker;
using publish::Destination;
using ui_style::Tone;

QString PublishingForm::q(const std::string& s)
{
    return QString::fromStdString(s);
}

PublishingForm::PublishingForm(QObject* parent)
    : QObject(parent),
      m_pick(
          [](const QString& from)
          {
              return PathPicker::native()(PathPicker::For::Folder, tr("Folder to publish to"), from);
          })
{
    fill();
}

QStringList PublishingForm::kinds()
{
    return { tr("By hand"), tr("A folder"), tr("GitHub"), tr("The fleet server") };
}

void PublishingForm::setPublishing(Publishing* publishing)
{
    m_publishing = publishing;

    // What a person is in the middle of typing is not taken away.
    const auto onChanged = [this]
    {
        m_edited ? emit changed() : fill();
    };

    connect(publishing, &Publishing::changed, this, onChanged);
    fill();
}

void PublishingForm::setServer(const QString& address)
{
    if (m_server == address)
    {
        return;
    }

    m_server = address;
    emit changed();
}

void PublishingForm::fill()
{
    const Destination destination = m_publishing ? m_publishing->destination() : Destination{};

    m_kind = destination.kind;

    m_texts =
    {
        q(destination.folder), q(destination.path), q(destination.repo), q(destination.branch), q(destination.api)
    };

    m_touched.clear();
    m_edited = false;
    emit changed();
}

void PublishingForm::undo()
{
    fill();
    say({}, Tone::Neutral);
    emit wiped();
}

void PublishingForm::setKind(int kind)
{
    if (kind == int(m_kind) || kind < ByHand || kind > Server)
    {
        return;
    }

    m_kind = Kind(kind);
    m_edited = true;
    emit wiped();
    say({}, Tone::Neutral);
}

void PublishingForm::edit(Field field, const QString& text)
{
    if (m_texts[field] == text)
    {
        return;
    }

    m_texts[field] = text;
    m_touched.insert(field);
    m_edited = true;
    say({}, Tone::Neutral);
}

void PublishingForm::say(const QString& text, Tone tone)
{
    m_said = text;
    m_tone = tone;
    emit changed();
}

Destination PublishingForm::entered() const
{
    Destination destination;
    destination.kind = m_kind;
    destination.server = m_server.toStdString();
    destination.folder = folder().toStdString();
    destination.path = path().trimmed().toStdString();
    destination.repo = repo().trimmed().toStdString();
    destination.branch = branch().trimmed().toStdString();
    destination.api = api().trimmed().toStdString();

    while (destination.api.ends_with('/'))
    {
        destination.api.pop_back();
    }

    return destination;
}

// The publisher's own check, with the other fields filled in well: so it can only be about this one.
QString PublishingForm::problemOf(Field field) const
{
    const Destination mine = entered();
    Destination destination;
    destination.kind = field == FolderField ? Kind::Folder : Kind::GitHub;
    destination.repo = "acme/policy";

    if (field == FolderField)
    {
        destination.folder = mine.folder;
    }

    if (field == PathField)
    {
        destination.path = mine.path;
    }

    if (field == RepoField)
    {
        destination.repo = mine.repo;
    }

    if (field == BranchField)
    {
        destination.branch = mine.branch;
    }

    if (field == ApiField)
    {
        destination.api = mine.api;
    }

    return q(destination.problem());
}

QStringList PublishingForm::problems() const
{
    QStringList out;

    for (int f = 0; f < FieldCount; ++f)
    {
        out << (m_touched.contains(f) ? problemOf(Field(f)) : QString());
    }

    return out;
}

QString PublishingForm::tokenProblem(const QString& token) const
{
    const QString trimmed = token.trimmed();

    return trimmed.isEmpty() || KeyRing::isToken(trimmed.toStdString()) ? QString() : tr("That isn't a token.");
}

QString PublishingForm::tokenHint() const
{
    return KeyRing::shared().hasGithubToken(entered().api) ? tr("Saved on this computer")
                                                           : tr("Needs write access to the repository");
}

QString PublishingForm::whyNot() const
{
    if (m_busy)
    {
        return tr("Reading what is published there.");
    }

    return m_kind == Kind::None ? QString() : q(entered().problem());
}

bool PublishingForm::edited() const
{
    return m_edited && (!m_publishing || entered().toJson().dump() != m_publishing->destination().toJson().dump());
}

QString PublishingForm::now() const
{
    const Kind kind = m_publishing ? m_publishing->destination().kind : Kind::None;

    return kind == Kind::Folder || kind == Kind::GitHub ? m_publishing->name() : kinds().value(int(kind));
}

void PublishingForm::chooseFolder()
{
    if (const QString pick = m_pick(folder()); !pick.isEmpty())
    {
        setFolder(pick);
    }
}

void PublishingForm::save(const QString& token)
{
    if (!m_publishing || !whyNot().isEmpty())
    {
        return;
    }

    const Destination destination = entered();

    const std::string secret = token.trimmed().toStdString();
    std::string why;
    if (destination.kind == Kind::GitHub && !secret.empty() &&
        !KeyRing::shared().saveGithubToken(destination.api, secret, &why))
    {
        return say(q(why), Tone::Danger);
    }

    emit wiped();
    m_edited = false;
    m_publishing->setDestination(destination);

    if (destination.kind == Kind::None)
    {
        return say(tr("Saved. You publish approved policies yourself."), Tone::Success);
    }

    m_busy = true;
    say({}, Tone::Neutral);

    auto file = [this, self = QPointer(this)](const QString& problem)
    {
        if (self)
        {
            answered(problem);
        }
    };

    m_publishing->bringUpToDate(std::move(file));
}

void PublishingForm::answered(const QString& problem)
{
    m_busy = false;

    if (problem.isEmpty())
    {
        return say(tr("Saved. The published policy was read."), Tone::Success);
    }

    if (problem.startsWith(QStringLiteral("Nothing is published")))
    {
        return say(tr("Saved. No policy is there yet."), Tone::Success);
    }

    say(tr("Saved, but it can't be read: %1").arg(problem), Tone::Danger);
}

} // namespace updraft::fleet_ui

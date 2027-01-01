#include "updraft/session_ui/SoundLineModel.h"

#include "updraft/model/ApproverLabel.h"
#include "updraft/session_ui/SoundReasons.h"
#include "updraft/sound/SoundGain.h"

#include <algorithm>
#include <cmath>

namespace updraft::fleet_ui
{

using desk::SoundLine;
using desk::SoundStep;

SoundLineModel::SoundLineModel(SoundLine line, QSettings* settings, QObject* parent)
    : QObject(parent),
      m_line(line),
      m_settings(settings),
      m_hereDevice(settings->value(key("device")).toString()),
      m_volume(std::clamp(settings->value(key("volume"), 1.0).toDouble(), 0.0, sound::SoundGain::kMost))
{}

// The loudspeaker is the same for the machine's sound and its microphone.
QString SoundLineModel::key(const char* what) const
{
    const bool device = QLatin1String(what) == QLatin1String("device");
    const char* line = mine() ? "voice" : device ? "speaker" : m_line == SoundLine::Room ? "room" : "machine";

    return QStringLiteral("desk/sound/%1/%2").arg(QLatin1String(line), QLatin1String(what));
}

QString SoundLineModel::name() const
{
    return mine() ? tr("My microphone") : m_line == SoundLine::Room ? tr("Their microphone") : tr("Their sound");
}

QString SoundLineModel::text() const
{
    if (m_state.step == SoundStep::Asking)
    {
        return m_line == SoundLine::Room ? tr("Asking them…") : tr("Starting…");
    }

    if (!on())
    {
        return name();
    }

    return m_muted ? tr("%1: muted").arg(name()) : tr("%1: on").arg(name());
}

QString SoundLineModel::act() const
{
    const bool stops = m_state.step != SoundStep::Off;
    switch (m_line)
    {
    case SoundLine::Machine:
        return stops ? tr("Stop hearing what the machine plays") : tr("Hear what the machine plays");
    case SoundLine::Room:
        return stops ? tr("Stop listening to its microphone") : tr("Ask to listen to its microphone");
    case SoundLine::Voice:
        return stops ? tr("Stop talking to the person there") : tr("Talk to the person there, from its speakers");
    }

    return {};
}

QString SoundLineModel::whyNot() const
{
    if (!m_sound)
    {
        return tr("The machine has not answered yet.");
    }

    return m_trusted ? m_whyNot : tr("Compare the codes first.");
}

QStringList SoundLineModel::names(const std::vector<sound::SoundDevice>& devices)
{
    QStringList out{ tr("The system's choice") };

    for (const sound::SoundDevice& d : devices)
    {
        out << QString::fromStdString(ApproverLabel::revealed(d.name));
    }

    return out;
}

QString SoundLineModel::hereName() const
{
    return mine() ? tr("My microphone") : tr("My speakers");
}

QStringList SoundLineModel::here() const
{
    return names(m_here);
}

int SoundLineModel::hereAt() const
{
    const auto matches = [this](const sound::SoundDevice& d)
    {
        return d.id == m_hereDevice.toStdString();
    };

    const auto at = std::ranges::find_if(m_here, matches);

    return at == m_here.end() ? 0 : int(at - m_here.begin()) + 1;
}

QString SoundLineModel::thereName() const
{
    return mine() ? tr("Their speakers") : tr("Their microphone");
}

QStringList SoundLineModel::there() const
{
    return m_there.empty() ? QStringList() : names(m_there);
}

void SoundLineModel::setVolume(double volume)
{
    const double wanted = std::isfinite(volume) ? std::clamp(volume, 0.0, sound::SoundGain::kMost) : 1;

    if (qFuzzyCompare(wanted + 1, m_volume + 1))
    {
        return;
    }

    m_volume = wanted;
    m_settings->setValue(key("volume"), m_volume);

    if (m_sound)
    {
        m_sound->setVolume(m_line, m_volume);
    }

    emit changed();
}

void SoundLineModel::toggle()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    const bool start = m_state.step == SoundStep::Off;

    if (start)
    {
        m_muted = false;
        m_sound->mute(m_line, false);
    }

    m_sound->turn(m_line, start, start && m_thereAt > 0 ? m_there[std::size_t(m_thereAt - 1)].id : std::string());
}

void SoundLineModel::toggleMute()
{
    if (!m_sound || !on())
    {
        return;
    }

    m_muted = !m_muted;
    m_sound->mute(m_line, m_muted);
    emit changed();
}

void SoundLineModel::chooseHere(int index)
{
    if (index < 0 || index > int(m_here.size()))
    {
        return;
    }

    m_hereDevice = index == 0 ? QString() : QString::fromStdString(m_here[std::size_t(index - 1)].id);
    m_settings->setValue(key("device"), m_hereDevice);
    useHere();
    emit hereChosen(m_hereDevice);
    emit changed();
}

void SoundLineModel::follow(const QString& device)
{
    m_hereDevice = device;
    emit changed();
}

void SoundLineModel::look()
{
    if (m_sound)
    {
        m_sound->lookForDevices();
    }
}

void SoundLineModel::useHere()
{
    if (!m_sound)
    {
        return;
    }

    if (mine())
    {
        m_sound->speakInto(m_hereDevice.toStdString());
    }
    else
    {
        m_sound->hearOn(m_hereDevice.toStdString());
    }
}

void SoundLineModel::chooseThere(int index)
{
    if (!m_sound || index < 0 || index > int(m_there.size()))
    {
        return;
    }

    m_thereAt = index;

    if (on())
    {
        m_sound->turn(m_line, true, index == 0 ? std::string() : m_there[std::size_t(index - 1)].id);
    }

    emit changed();
}

void SoundLineModel::attach(desk::ViewerSound* sound)
{
    m_sound = sound;
    m_state = {};
    m_whyNot = tr("The machine has not answered yet.");
    m_there.clear();
    m_thereAt = 0;
    m_level = 0;
    m_muted = false;
    m_trusted = false;

    if (m_sound)
    {
        m_hereDevice = m_settings->value(key("device")).toString();
        m_sound->setVolume(m_line, m_volume);
        useHere();
    }

    emit changed();
    emit levelChanged();
}

void SoundLineModel::allow(bool trusted)
{
    if (std::exchange(m_trusted, trusted) != trusted)
    {
        emit changed();
    }
}

void SoundLineModel::refresh()
{
    if (!m_sound)
    {
        return;
    }

    const desk::ViewerSound::State before = std::exchange(m_state, m_sound->state(m_line));
    const desk::Messages::SoundOffer offer = m_sound->offer();

    m_whyNot = offer.there ? SoundReasons::text(QString::fromStdString(offer.whyNot[std::size_t(m_line)]))
                           : tr("The machine has not said yet what it can.");
    m_here = mine() ? m_sound->microphones() : m_sound->speakers();
    m_there = mine() ? offer.speakers : microphone() ? offer.microphones : std::vector<sound::SoundDevice>();
    m_thereAt = m_thereAt > int(m_there.size()) ? 0 : m_thereAt;
    emit changed();

    if (!(before == m_state) && m_state.why != before.why) // "" = what was said before is over
    {
        emit said(SoundReasons::text(QString::fromStdString(m_state.why)));
    }
}

void SoundLineModel::measure()
{
    const double now = m_sound && !m_muted ? m_sound->level(m_line) : 0;
    if (!qFuzzyCompare(now + 1, m_level + 1))
    {
        m_level = now;
        emit levelChanged();
    }
}

} // namespace updraft::fleet_ui

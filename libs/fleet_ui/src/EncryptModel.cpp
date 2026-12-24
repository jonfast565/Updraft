#include "updraft/fleet_ui/EncryptModel.h"

namespace updraft::fleet_ui {

void EncryptModel::begin(PrivateScripts *scripts, const PushTarget &target)
{
    m_scripts = scripts;
    m_target = target;
    m_declined = false;
    look();
}

void EncryptModel::look()
{
    m_offer = m_scripts ? m_scripts->offer(m_target) : PrivateScripts::Offer();
    emit changed();
}

QString EncryptModel::note() const
{
    const QString clear = tr("Not encrypted: the fleet server keeps its text.");
    if (blocked()) return m_offer.problem + u' ' + tr("Untick to send it in clear.");
    if (on()) return m_offer.keys.isEmpty() ? tr("The fleet server can't read it.") : tr("The fleet server can't read it. New keys: compare them.");
    return m_offer.problem.isEmpty() ? clear : clear + u' ' + m_offer.problem;
}

QString EncryptModel::about() const
{
    const QString all = tr("An encrypted script can be read by the machines listed now and by you; its output opens only with your signing key. "
                           "The server still sees who gets it, the exit code and the names of the checks. A machine takes part when its owner sets scripts.encryption.");
    return m_offer.keys.isEmpty() ? all : all + QStringLiteral("\n\n") + tr("New keys. The machine itself shows its own with: updraftd desk-fingerprint") + u'\n' + m_offer.keys;
}

void EncryptModel::toggle()
{
    if (!offered()) return;
    m_declined = !m_declined;
    emit changed();
}

void EncryptModel::accept()
{
    if (!mayAccept() || !m_scripts) return;
    m_scripts->acceptKeys(m_target);
    look();
}

} // namespace updraft::fleet_ui

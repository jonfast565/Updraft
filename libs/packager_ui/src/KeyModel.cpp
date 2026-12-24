#include "updraft/packager_ui/KeyModel.h"

#include <QFileDialog>
#include <QFileInfo>

namespace updraft::packager_ui {

using keys::KeyRef;
using keys::KeyRing;

KeyModel::KeyModel(keys::Role role, QObject *parent) : QObject(parent), m_role(role), m_pick([] { return QFileDialog::getOpenFileName(nullptr, tr("Signing key file")); })
{
    look();
}

KeyRef KeyModel::key() const
{
    if (m_saved) return KeyRef::saved(m_role);
    return m_problem.isEmpty() ? KeyRef::file(m_path.toStdString()) : KeyRef();
}

QString KeyModel::file() const { return m_path.isEmpty() ? QString() : QFileInfo(m_path).fileName(); }
QString KeyModel::other() const { return !m_there ? QString() : m_saved ? tr("Use another key…") : tr("Use the saved key"); }
bool KeyModel::mayRemember() const { return !m_there && KeyRing::shared().lasting(); }   // a saved one is replaced in Settings, not in passing

void KeyModel::setRole(keys::Role role)
{
    m_role = role;
    look();
}

void KeyModel::setRemember(bool on)
{
    m_remember = on;
    emit changed();
}

void KeyModel::begin()
{
    m_wantsFile = false;
    m_path.clear();
    m_problem.clear();
    look();
}

void KeyModel::look()
{
    m_there = KeyRing::shared().signer(m_role).has_value();
    const std::string problem = m_there ? KeyRing::shared().problem(m_role) : std::string();
    m_saved = m_there && !m_wantsFile && problem.empty();
    m_note = m_saved ? QString() : QString::fromStdString(problem);
    emit changed();
}

void KeyModel::choose()
{
    if (const QString path = m_pick(); !path.isEmpty()) use(path);
}

// Looked at when it is picked, so that a wrong file shows here and not after everything else was filled in.
void KeyModel::use(const QString &path)
{
    m_path = path;
    const auto key = path.isEmpty() ? keys::SigningKey() : keys::SigningKey::load(KeyRef::file(path.toStdString()));
    m_problem = path.isEmpty() ? QString() : QString::fromStdString(key.error);
    m_wantsFile = m_there;
    look();
}

// Going back to the saved one asks the system for it once more.
void KeyModel::switchOver()
{
    m_wantsFile = m_saved;
    if (!m_wantsFile) KeyRing::shared().askAgain();
    m_path.clear();
    m_problem.clear();
    look();
}

QString KeyModel::accepted()
{
    KeyRing &ring = KeyRing::shared();
    if (m_saved || !m_remember || !mayRemember() || !ready()) return {};
    const auto key = keys::SigningKey::load(this->key());
    std::string why;
    if (!key.ok() || ring.add(key.key, m_role, &why)) return {};   // whoever signs with a bad one says so
    return QString::fromStdString(why);
}

} // namespace updraft::packager_ui

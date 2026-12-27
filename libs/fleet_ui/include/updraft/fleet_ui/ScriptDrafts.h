// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptDrafts.h                                                                      |
// | Description: The editor's own files in one folder: the scripts opened lately (their paths), and  |
// |              a draft of every open editor's unsaved text.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ScriptDraft.h"

#include <QLockFile>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

namespace updraft::fleet_ui
{

// The editor's own files in one folder: the scripts opened lately (their paths), and a draft of every open editor's
// unsaved text. A draft is readable only by its owner, because scripts can hold secrets, and goes away when its text is
// saved or thrown away on purpose. Each editor keeps a lock on its draft, so another console leaves it alone.
class UPDRAFT_FLEET_UI_EXPORT ScriptDrafts
{
public:
    explicit ScriptDrafts(const QString& dir); // "" = keep nothing
    ~ScriptDrafts();

    QString dir() const { return m_dir; }

    bool save(const ScriptDraft& d);
    void discard();
    // The newest draft whose editor is gone, and takes it over (its file becomes this editor's).
    std::optional<ScriptDraft> recover();

    QStringList recent() const;
    void addRecent(const QString& path);
    static constexpr int kMaxRecent = 10;

private:
    QString file(const QString& id) const { return m_dir + u'/' + id + QStringLiteral(".draft"); }

    bool own(const QString& id);
    static std::optional<ScriptDraft> read(const QString& path);
    QString m_dir;
    QString m_id;
    std::unique_ptr<QLockFile> m_lock;
};

} // namespace updraft::fleet_ui

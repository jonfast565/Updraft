// +--------------------------------------------------------------------------------------------------+
// | File:        EditorTabs.h                                                                        |
// | Description: The scripts open in the console's editor.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/OpenDocuments.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ScriptEditorDesk.h"

namespace updraft::fleet_ui
{

// The scripts open in the console's editor. Each tab has its own text, machines, limits, output and results.
class UPDRAFT_FLEET_UI_EXPORT EditorTabs : public code_edit::OpenDocuments, public ScriptDesk::Editor
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by EditorWindow")
    Q_PROPERTY(updraft::fleet_ui::ScriptEditorDesk* desk READ desk NOTIFY currentChanged FINAL) // of the tab in front
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged FINAL)                      // name, folder, path
public:
    EditorTabs(ConsoleCore* core, const QString& draftsDir, QObject* parent = nullptr);

    ScriptEditorDesk* desk() const { return static_cast<ScriptEditorDesk*>(front()); }

    ScriptEditorDesk* at(int i) const { return static_cast<ScriptEditorDesk*>(desks().at(i)); }

    QVariantList recent() const;

    void setAskOpen(ScriptSource::AskPath ask) { m_askOpen = std::move(ask); } // tests answer for the person

    void recover(); // unsaved text of editors that are gone; once the window is there
    void forget();  // someone else signs in: what came back goes

    // ScriptDesk::Editor
    void show(const QStringList& machines) override;
    void openText(const ScriptDesk::Text& text, const QStringList& machines) override;

    void startNew() override;              // in the language of the one in front
    Q_INVOKABLE void startFrom(int which); // a template of that language
    Q_INVOKABLE void open();

    Q_INVOKABLE void openRecent(const QString& path) { openFile(path); }

    void openFile(const QString& path);

signals:
    void recentChanged();
    void shown(); // the window in front, please

protected:
    About about(const QObject* desk) const override;
    bool settled(QObject* desk) override;
    bool blank(const QObject* desk) const override;

private:
    static QString patterns();

    ScriptEditorDesk* make();
    ScriptEditorDesk* room(); // a new tab, or the one in front when there is nothing in it
    ConsoleCore* m_core;
    QString m_draftsDir;
    ScriptSource::AskPath m_askOpen;
};

} // namespace updraft::fleet_ui

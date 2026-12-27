// +--------------------------------------------------------------------------------------------------+
// | File:        IdeTabs.h                                                                           |
// | Description: The installer scripts that are open.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/OpenDocuments.h"
#include "updraft/ide_ui/IdeDesk.h"

namespace updraft::ide_ui
{

// The installer scripts that are open. Each tab has its own text, forms, problems and build.
class UPDRAFT_IDE_UI_EXPORT IdeTabs : public code_edit::OpenDocuments
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by IdeWindow")
    Q_PROPERTY(updraft::ide_ui::IdeDesk* desk READ desk NOTIFY currentChanged FINAL) // of the tab in front
    Q_PROPERTY(QStringList recent READ recent NOTIFY recentChanged FINAL)            // files, the newest first
public:
    explicit IdeTabs(QSettings* settings = nullptr, QObject* parent = nullptr); // `settings` has to outlive it

    IdeDesk* desk() const { return static_cast<IdeDesk*>(front()); }

    IdeDesk* at(int i) const { return static_cast<IdeDesk*>(desks().at(i)); }

    QStringList recent() const { return m_recent; }

    void setAsk(const FileAsk::Ask& ask); // tests answer for the person

    void startNew() override;
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE void open(const QString& path); // in front when it is open already

signals:
    void recentChanged();
    void previewMade(updraft::ide_ui::IdeDesk* desk);
    void previewEnding(updraft::ide_ui::IdeDesk* desk); // its session goes

protected:
    About about(const QObject* desk) const override;

    bool settled(QObject* desk) override { return static_cast<IdeDesk*>(desk)->mayClose(); }

    bool blank(const QObject* desk) const override;

private:
    IdeDesk* make();
    void used(const QString& path);
    void setRecent(QStringList files);
    QSettings* m_settings;
    FileAsk::Ask m_ask;
    QStringList m_recent;
};

} // namespace updraft::ide_ui

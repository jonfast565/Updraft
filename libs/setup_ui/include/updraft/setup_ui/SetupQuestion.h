// +--------------------------------------------------------------------------------------------------+
// | File:        SetupQuestion.h                                                                     |
// | Description: A MessageBox of the script.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <future>
#include <memory>
#include <string>

namespace updraft::setup_ui
{

// A MessageBox of the script. The run waits in ask(), on its own thread, until the person has answered in the window.
class UPDRAFT_SETUP_UI_EXPORT SetupQuestion : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(bool open READ open NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL)
    Q_PROPERTY(QStringList answers READ answers NOTIFY changed FINAL)
    Q_PROPERTY(int standard READ standard NOTIFY changed FINAL) // the one that has the keyboard: the script's /SD
public:
    using QObject::QObject;
    std::string ask(const std::string& type, const std::string& text, const std::string& standard); // "IDYES", ...
    void giveUp(); // nobody will answer: it and all later ones get the standard answer

    bool open() const { return m_pending != nullptr; }

    QString text() const { return m_text; }

    QStringList answers() const;

    int standard() const { return m_standard; }

    Q_INVOKABLE void answer(int index);
    Q_INVOKABLE void dismiss(); // Escape: no, or cancel

signals:
    void changed();

private:
    using Pending = std::shared_ptr<std::promise<std::string>>;
    static QStringList idsOf(const QString& type);
    static QString labelOf(const QString& id);
    void show(const QString& type, const QString& text, const QString& standard, const Pending& pending);
    void settle(const QString& id);
    Pending m_pending;
    QString m_text;
    QString m_fallback;
    QStringList m_ids;
    int m_standard = 0;
    std::atomic<bool> m_over{ false };
};

} // namespace updraft::setup_ui

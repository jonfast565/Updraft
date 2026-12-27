// +--------------------------------------------------------------------------------------------------+
// | File:        NeedsForm.h                                                                         |
// | Description: What a computer needs before the program is installed: the `Requires` lines of the  |
// |              script as a form.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/ide_ui/NeedRow.h"
#include "updraft/ide_ui/ScriptBuild.h"
#include "updraft/uds/FormSource.h"
#include "updraft/ui_style/BackgroundJob.h"

#include <QQmlListProperty>
#include <QVariantList>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::ide_ui
{

// What a computer needs before the program is installed: the `Requires` lines of the script as a form. Like PagesDesk
// it asks for line changes and is given the changed script back.
class UPDRAFT_IDE_UI_EXPORT NeedsForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by IdeDesk")
    Q_PROPERTY(QQmlListProperty<updraft::ide_ui::NeedRow> systems READ systemList CONSTANT FINAL)
    Q_PROPERTY(QQmlListProperty<updraft::ide_ui::NeedRow> sizes READ sizeList CONSTANT FINAL)
    Q_PROPERTY(QQmlListProperty<updraft::ide_ui::NeedRow> programs READ programList NOTIFY programsChanged FINAL)
    Q_PROPERTY(QStringList runtimes READ runtimes CONSTANT FINAL) // that can be added
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)       // why the last change was not made
    Q_PROPERTY(bool checking READ checking NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed FINAL) // of this computer: {text, tone}
public:
    using Judge = std::function<QString(const uds::FormSource::Change&)>;
    NeedsForm(Judge judge, std::function<ScriptBuild::Script()> script, QObject* parent = nullptr);
    ~NeedsForm() override;
    void setScript(const QString& script);
    bool hasLine(int line) const; // whether a line of the script is one of these
    void commit();
    void letGo(); // gives up what has a problem

    QList<NeedRow*> systems() const { return m_systems; }

    QList<NeedRow*> sizes() const { return m_sizes; }

    QList<NeedRow*> programs() const { return m_programs; }

    NeedRow* row(const QString& id) const; // of a system or a size
    static QStringList runtimes();

    QString said() const { return m_said; }

    bool checking() const { return m_job.running(); }

    QVariantList results() const { return m_results; }

    Q_INVOKABLE void addRuntime(int which); // of runtimes()
    Q_INVOKABLE void addProgram();
    Q_INVOKABLE void checkHere();

signals:
    void changed();
    void programsChanged();
    void added(); // the last program is to be filled in next
    void edited(const std::vector<updraft::uds::FormSource::Edit>& edits);
    void lineWanted(int line);
    void checked();

private:
    using Requirement = uds::FormSource::Requirement;
    using Change = uds::FormSource::Change;

    static QString q(const std::string& s);
    static std::pair<QString, QString> parts(const std::string& value);
    static std::string joined(const QString& name, const QString& version);

    QQmlListProperty<NeedRow> systemList() { return { this, &m_systems }; }

    QQmlListProperty<NeedRow> sizeList() { return { this, &m_sizes }; }

    QQmlListProperty<NeedRow> programList() { return { this, &m_programs }; }

    NeedRow* made(const NeedRow::Kind& kind, std::optional<Change> (NeedsForm::*change)(const NeedRow&) const);
    int only(const char* kind) const; // the line of that kind the form stands for, or -1
    bool inForm(int index) const;
    // What is said of one system; nothing when it isn't among them.
    static std::optional<QString> versionOf(const QString& system, const std::vector<std::string>& values);
    void fill();
    void fillPrograms();
    static NeedRow::Kind kindOf(const Requirement& r);
    // What has to change for what a row says; nothing when it is so already.
    std::optional<Change> systemChange(const NeedRow& row) const;
    std::optional<Change> sizeChange(const NeedRow& row) const;
    std::optional<Change> programChange(const NeedRow& row) const;
    std::optional<Change> set(const char* kind, const std::vector<std::string>& values) const;
    void weigh(NeedRow* row, const std::optional<Change>& change) const;
    void add(const Requirement& r);
    bool ask(const Change& change);
    void show(const ScriptBuild::Checked& found);

    Judge m_judge;
    std::function<ScriptBuild::Script()> m_build;
    std::unique_ptr<uds::FormSource> m_source;
    QString m_script;
    QString m_said;
    QList<NeedRow*> m_systems;
    QList<NeedRow*> m_sizes;
    QList<NeedRow*> m_programs;
    QStringList m_shape; // what the programs are: they are made again only when it changes
    QVariantList m_results;
    ui_style::BackgroundJob m_job; // last: its thread uses the rest
};

} // namespace updraft::ide_ui

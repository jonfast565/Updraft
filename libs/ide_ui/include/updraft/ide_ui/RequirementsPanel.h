#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/ide_ui/ScriptBuild.h"
#include "updraft/uds/FormSource.h"
#include "updraft/ui_style/BackgroundJob.h"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>
#include <memory>

namespace updraft::ide_ui {

// What a computer needs before the program is installed: the `Requires` lines of the script as a form. Like the form
// designer it asks for line changes and is given the changed script back.
class UPDRAFT_IDE_UI_EXPORT RequirementsPanel : public QWidget {
    Q_OBJECT
public:
    explicit RequirementsPanel(QWidget *parent = nullptr);
    void setScript(const QString &script);
    void setBuildSource(std::function<ScriptBuild::Script()> source) { m_build = std::move(source); }   // for checking this computer
    bool hasLine(int line) const;   // whether a line of the script is one of these
    void commit();

    QCheckBox *systemBox(const QString &os) const { return findChild<QCheckBox *>(QStringLiteral("os-") + os); }
    QLineEdit *versionEdit(const QString &os) const { return findChild<QLineEdit *>(QStringLiteral("version-") + os); }
    QLineEdit *diskEdit() const { return m_disk; }
    QLineEdit *memoryEdit() const { return m_memory; }
    QPushButton *addButton() const { return m_add; }
    void add(const QString &kind, const QString &name);   // a runtime or a command
    struct Row { QWidget *box; QLineEdit *name, *version; QToolButton *remove; int index; };
    const QList<Row> &rows() const { return m_rows; }
    QPushButton *checkButton() const { return m_check; }
    QListWidget *results() const { return m_results; }
    QLabel *message() const { return m_message; }

signals:
    void changed(const std::vector<updraft::uds::FormSource::Edit> &edits);
    void lineWanted(int line);
    void checked();

private:
    using Requirement = uds::FormSource::Requirement;
    QWidget *buildSystems();
    QWidget *buildSizes();
    QWidget *buildPrograms();
    QWidget *buildCheck();
    int only(const char *kind) const;          // the line of that kind the form stands for, or -1
    bool inForm(int index) const;
    void fill();
    void fillRows();
    void rebuildRows(const QList<int> &indexes);
    Row makeRow(int index);
    static QString title(const Requirement &r);
    static std::string typedVersion(const QLineEdit *e);
    void applySystems();
    void applySize(const char *kind, QLineEdit *edit);
    void applyRow(int row);
    void set(const char *kind, const std::vector<std::string> &values);
    bool ask(const uds::FormSource::Change &change);
    void checkHere();
    void showResults(const std::vector<std::pair<bool, QString>> &lines, const QString &error);

    std::unique_ptr<uds::FormSource> m_source;
    std::function<ScriptBuild::Script()> m_build;
    QString m_script;
    bool m_filling = false;
    QLineEdit *m_disk, *m_memory;
    QVBoxLayout *m_rowLayout;
    QList<Row> m_rows;
    QStringList m_shape;                       // what the rows are: they are made again only when it changes
    QPushButton *m_add, *m_check;
    QListWidget *m_results;
    QLabel *m_message;
    ui_style::BackgroundJob m_job{this};
};

} // namespace updraft::ide_ui

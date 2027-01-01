// +--------------------------------------------------------------------------------------------------+
// | File:        FileForm.h                                                                          |
// | Description: One file operation for machines: what it does, with which files of this computer or |
// |              of theirs, and where to.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Operation.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SendForm.h"

namespace updraft::fleet_ui
{

// One file operation for machines: what it does, with which files of this computer or of theirs, and where to. A path
// on the machines may begin with a place that each of them fills in, such as "{logs}".
class UPDRAFT_FLEET_FORMS_EXPORT FileForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL) // into kinds
    Q_PROPERTY(QStringList places READ places CONSTANT FINAL)         // what a path may begin with
    Q_PROPERTY(bool sends READ sends NOTIFY changed FINAL)            // files of this computer
    Q_PROPERTY(bool several READ several NOTIFY changed FINAL)        // paths, not only one
    Q_PROPERTY(bool hasFolder READ hasFolder NOTIFY changed FINAL)    // it goes into one
    Q_PROPERTY(bool hasName READ hasName NOTIFY changed FINAL)        // it gets a new one
    Q_PROPERTY(bool mayReplace READ mayReplace NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* files READ files CONSTANT FINAL) // text, line: of this computer
    Q_PROPERTY(updraft::quick_style::RowsModel* paths READ paths CONSTANT FINAL) // text: on the machines
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed FINAL)        // the only one, or the one being typed
    Q_PROPERTY(QString pathProblem READ pathProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString to READ to WRITE setTo NOTIFY changed FINAL)
    Q_PROPERTY(QString toProblem READ toProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool replace READ replace WRITE setReplace NOTIFY changed FINAL)
public:
    using Kind = files::Operation::Kind;

    // Which files or which folder of this computer; nothing: the person thought better of it.
    struct Choose
    {
        std::function<QStringList()> files;
        std::function<QString()> folder;
    };

    explicit FileForm(QObject* parent = nullptr);

    void setChoose(Choose choose) { m_choose = std::move(choose); }

    void begin() override;
    void use(const files::Operation& op); // as it was done elsewhere

    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList losses() const override;

    bool isPrivate() const override { return true; }

    QStringList leaves() const override { return sends() ? m_files : QStringList(); }

    BuiltCommand build(const Order& o) const override;

    QStringList kinds() const;

    int kind() const { return int(m_kind); }

    void setKind(int kind);
    QStringList places() const;

    bool sends() const { return m_kind == Kind::Send; }

    bool several() const { return !sends() && m_kind != Kind::Rename && m_kind != Kind::MakeFolder; }

    bool hasFolder() const { return sends() || m_kind == Kind::Copy || m_kind == Kind::Move; }

    bool hasName() const { return m_kind == Kind::Rename; }

    bool mayReplace() const { return hasFolder(); }

    RowsModel* files() { return &m_fileRows; }

    RowsModel* paths() { return &m_pathRows; }

    QString path() const { return m_path; }

    void setPath(const QString& path);
    QString pathProblem() const;

    QString to() const { return m_to; }

    void setTo(const QString& to);
    QString toProblem() const;

    bool replace() const { return m_replace; }

    void setReplace(bool on);

    Q_INVOKABLE void chooseFiles();
    Q_INVOKABLE void chooseFolder();
    Q_INVOKABLE void dropFile(const QString& file);
    Q_INVOKABLE void addPath(); // the typed one
    Q_INVOKABLE void dropPath(const QString& path);

private:
    void add(const QStringList& files);
    void put();
    files::Operation operation() const;
    static std::string plain(const QString& typed); // "C:\\a\\" is "C:/a"
    static QString problemOf(const QString& path);

    Choose m_choose;
    Kind m_kind = Kind::Send;
    QStringList m_files;
    QStringList m_paths;
    QStringList m_sentBefore; // names of files that have to be chosen again
    QString m_path;
    QString m_to;
    bool m_replace = false;
    RowsModel m_fileRows;
    RowsModel m_pathRows;
};

} // namespace updraft::fleet_ui

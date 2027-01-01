// +--------------------------------------------------------------------------------------------------+
// | File:        DiskTree.h                                                                          |
// | Description: The folders of a machine as a tree, each to be opened and closed.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/files/Messages.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/session_ui/Export.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace updraft::fleet_ui
{

// The folders of a machine as a tree, each to be opened and closed. What is in one is asked for when it is opened, a
// page of it at a time: others come when somebody scrolls to them, and the far ones go again. The folder that is shown
// beside it is always in the tree: the ones above it are opened.
class UPDRAFT_SESSION_UI_EXPORT DiskTree : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DiskDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, depth, sign, glyph
    Q_PROPERTY(bool leading READ leading NOTIFY leadingChanged FINAL)          // what is around the way is still coming
public:
    enum Sign
    {
        None,
        Plus, // there may be folders in it
        Minus,
        Way // leads to something that was found, and wasn't found itself
    };
    Q_ENUM(Sign)

    static constexpr int kPage = 200; // folders

    using Ask = std::function<std::uint32_t(const files::Messages::Page&)>; // take() follows, with this number

    explicit DiskTree(Ask ask, QObject* parent = nullptr);
    ~DiskTree() override;

    RowsModel* rows() { return &m_rows; }

    bool leading() const { return !m_way.empty(); }

    void setRoots(const std::vector<files::Entry>& roots);
    bool take(const files::Messages::Paged& page); // false: it was not asked for here
    void again(const std::string& folder);         // what is in it may be something else now
    void setHidden(bool shown);
    void reveal(const std::string& folder);
    void clear();

    Q_INVOKABLE void toggle(const QString& key);
    Q_INVOKABLE void open(const QString& key, bool on);
    Q_INVOKABLE void watch(int first, int last);  // the rows in sight
    Q_INVOKABLE bool more(const QString& key);    // false: this row is a folder, not the others of one
    Q_INVOKABLE QString back(const QString& key); // closes it, or says which folder it is in when it isn't open

signals:
    void leadingChanged();

private:
    struct Node;

    Node* find(const std::string& folder) const;
    Node* rootOf(const std::string& folder) const; // the nearest one above
    static Node* led(Node& node, const std::string& folder);
    static std::unique_ptr<Node> release(Node& node, const std::string& path);
    void unfold(Node& node);
    void ask(Node& node, int page);
    void leave(Node& node) const;
    void drop(Node& node, int page) const;
    void trim(Node& node, int last) const;
    void add(const Node& node, int depth, QList<QVariantMap>* out) const;
    static void addRest(const Node& node, int depth, bool above, QList<QVariantMap>* out);
    void show();

    Ask m_ask;
    std::vector<std::unique_ptr<Node>> m_roots;
    std::map<std::uint32_t, std::pair<std::string, int>> m_asked; // the folder and the page for each question
    std::set<std::string> m_open;                                 // also those that are not here now
    std::set<std::uint32_t> m_way; // questions for the folders above the one that is shown
    std::string m_shown;
    bool m_hidden = false;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui

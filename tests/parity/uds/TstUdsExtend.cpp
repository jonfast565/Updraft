#include "../../gui/support/QtKeys.h"
#include "../../gui/support/QtTestUtil.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/uds/EnvBackend.h"
#include "updraft/uds/FaultInjection.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds/OpProgress.h"
#include "updraft/uds/OpRegistry.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RequirementStatus.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/TraceEvent.h"
#include "updraft/uds/Undo.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtCore>
#include <QObject>

using namespace updraft;
using namespace updraft::uds;

// The runtime is open for extension: new ops, undo kinds, env backends and uninstall replayers register
// themselves; none of these tests touch engine code.
class TstUdsExtend : public QObject
{
public:
    // Journal rows keep the bytes the Qt writer gave them, so rows from either build read back the same.
    void undoRowsMatchTheQtWriter()
    {
        const QString odd = QString::fromUtf8("/tmp/a \"q\" \\b\t\x01\x1f/\u00e9\u2028\xf0\x9f\x98\x80/\x7f</x>");

        const std::string text = odd.toStdString();
        const Undo::List mine
        {
            Undo::removeFile(text),
            Undo::removeDir(text),
            Undo::restoreFile(text, text + ".bak", 0755),
            Undo::restoreMove(text, "/x"),
            Undo::chmod(text, 0),
            Undo::restoreSymlink(text, "../t"),
            Undo::makeDir(text, -1)
        };

        const QJsonArray qt
        {
            QJsonObject{ { "k", "remove_file" }, { "path", odd } },
            QJsonObject{ { "k", "remove_dir" }, { "path", odd } },
            QJsonObject{ { "k", "restore_file" }, { "path", odd }, { "backup", odd + ".bak" }, { "mode", 0755 } },
            QJsonObject{ { "k", "restore_move" }, { "from", odd }, { "to", "/x" } },
            QJsonObject{ { "k", "chmod" }, { "path", odd }, { "mode", 0 } },
            QJsonObject{ { "k", "restore_symlink" }, { "path", odd }, { "target", "../t" } },
            QJsonObject{ { "k", "make_dir" }, { "path", odd }, { "mode", -1 } }
        };

        const QByteArray want = QJsonDocument(qt).toJson(QJsonDocument::Compact);

        UPDRAFT_COMPARE(QByteArray::fromStdString(base::Json(mine).dump()), want);

        const auto back = base::Json::parse(want.toStdString());

        REQUIRE(back);
        UPDRAFT_COMPARE(back->array(), mine);
    }
};

UPDRAFT_CASE(TstUdsExtend, undoRowsMatchTheQtWriter)

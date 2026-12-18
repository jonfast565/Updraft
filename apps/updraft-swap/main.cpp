// updraft-swap: finishes an agent self-update (see updraft/swap/Swap.h). Run by the agent from <stateDir>/swap/ with
// `--dir <stateDir>/swap`; running it again on the same directory resumes an interrupted swap.
#include "updraft/swap/Swap.h"

#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    const int i = args.indexOf(QStringLiteral("--dir"));
    if (i < 0 || i + 1 >= args.size()) {
        QTextStream(stderr) << "usage: updraft-swap --dir <stateDir>/swap\n";
        return 2;
    }
    const updraft::swap::SwapState s = updraft::swap::SwapRunner(args[i + 1]).run();
    QTextStream(stderr) << "updraft-swap: " << updraft::swap::phaseName(s.phase) << (s.error.isEmpty() ? QString() : QStringLiteral(": ") + s.error) << "\n";
    return s.phase == updraft::swap::Phase::Committed ? 0 : (s.phase == updraft::swap::Phase::RolledBack ? 1 : 3);
}

#include "updraft/uds/Diagnostic.h"

namespace updraft::uds {

QString Diagnostic::toString() const
{
    QString s = QStringLiteral("%1:%2:%3: %4: %5")
                    .arg(file)
                    .arg(line)
                    .arg(col > 0 ? col : 1)
                    .arg(severity == Severity::Error ? QStringLiteral("error") : QStringLiteral("warning"), message);
    for (const QString &f : includedFrom)
        s += QStringLiteral("\n  included from %1").arg(f);
    return s;
}

} // namespace updraft::uds

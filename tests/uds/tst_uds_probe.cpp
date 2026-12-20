#include "updraft/base/Fs.h"
// SystemProbe against the Qt calls it replaces in Prerequisites (QVersionNumber, QRegularExpression,
// QOperatingSystemVersion, QStorageInfo).
#include "updraft/uds/SystemProbe.h"

#include <QDir>
#include <QOperatingSystemVersion>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>
#include <QVersionNumber>

using updraft::uds::SystemProbe;

namespace reference {





} // namespace reference

namespace {
} // namespace

class TstUdsProbe : public QObject {
public:


};


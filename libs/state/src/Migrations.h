#pragma once
#include <QStringList>
#include <vector>

namespace updraft::migrations {
// Index i holds the statements that take the schema from version i to i+1.
const std::vector<QStringList> &all();
}

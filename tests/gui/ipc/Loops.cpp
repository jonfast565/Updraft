#include "../../ipc/Loops.h"

#include "../../ipc/Loop.h"
#include "QtLoop.h"

#include <QtCore>
#include <vector>

std::vector<std::string> Loops::names()
{
    return { "qt" };
}

std::unique_ptr<Loop> Loops::make(const std::string&)
{
    return std::make_unique<QtLoop>();
}

#include "Pipe.h"

#include "In.h"
#include "PipeOut.h"

using namespace updraft::files;

std::shared_ptr<Courier::Incoming> Pipe::incoming(const Operation&)
{
    return std::make_shared<In>(this);
}

std::shared_ptr<Courier::Outgoing> Pipe::outgoing(const Operation&)
{
    return std::make_shared<PipeOut>(this);
}

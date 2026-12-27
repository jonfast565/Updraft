#include "updraft/io/HttpResponse.h"

#include "HeaderList.h"

namespace updraft::io
{

std::string HttpResponse::header(std::string_view name) const
{
    return HeaderList::find(headers, name);
}

} // namespace updraft::io

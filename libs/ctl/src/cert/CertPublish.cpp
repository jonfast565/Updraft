#include "CertPublish.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>

using namespace updraft;
using base::Fs;

int CertPublish::run() const
{
    std::string why;

    if (word(1).empty() || !m_place.onServer())
    {
        return bad("publish needs a file and --server URL");
    }

    const auto text = Fs::readFile(word(1), certs::RenewalRound::kMaxBytes, &why);
    const auto parsed = text ? base::Json::parse(*text, &why) : std::nullopt;

    if (!parsed)
    {
        return fail(why);
    }

    if (why = m_place.send(*parsed); !why.empty())
    {
        return fail(why);
    }

    m_w.out << "published on " << m_p.value("server") << "\n";
    return kOk;
}

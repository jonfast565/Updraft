#include "Names.h"

#include "updraft/legacy/Paths.h"

#include <cstdio>
#include <mbedtls/oid.h>

namespace updraft::legacy
{

std::string Names::common() const
{
    std::string last;

    for (const mbedtls_x509_name* n = first(); n; n = n->next)
    {
        if (key(*n) == "CN")
        {
            last = value(*n);
        }
    }

    return last;
}

std::string Names::whole() const
{
    std::string all;

    for (const mbedtls_x509_name* n = first(); n; n = n->next)
    {
        const std::string k = key(*n);

        if (k.empty())
        {
            return {};
        }

        all = k + "=" + quoted(value(*n)) + (all.empty() ? "" : ", ") + all;
    }

    return all;
}

std::string Names::key(const mbedtls_x509_name& n)
{
    const char* found = nullptr;

    if (mbedtls_oid_get_attr_short_name(&n.oid, &found) != 0)
    {
        return {};
    }

    const std::string k = found;
    return k == "ST" ? "S" : k == "emailAddress" ? "E" : k;
}

std::string Names::quoted(const std::string& v)
{
    if (!v.empty() && v.find_first_of(",+=\"\n<>#;") == std::string::npos && v.front() != ' ' && v.back() != ' ')
    {
        return v;
    }

    std::string out = "\"";

    for (const char c : v)
    {
        out += c == '"' ? "\"\"" : std::string(1, c);
    }

    return out + "\"";
}

} // namespace updraft::legacy

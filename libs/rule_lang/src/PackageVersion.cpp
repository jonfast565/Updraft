#include "updraft/rule_lang/PackageVersion.h"

#include "Debian.h"
#include "Rpm.h"

namespace updraft::fleet
{

namespace
{

template <class Order>
std::optional<int> compareAs(std::string_view a, std::string_view b)
{
    const auto pa = Order::parts(a);
    const auto pb = Order::parts(b);

    if (!pa || !pb)
    {
        return std::nullopt;
    }

    if (const int c = Debian::compareNumbers(pa->epoch, pb->epoch))
    {
        return c;
    }

    if (const int c = Order::compare(pa->version, pb->version))
    {
        return c;
    }

    return Order::release(*pa, *pb);
}

}

std::optional<PackageVersion::Scheme> PackageVersion::schemeFor(std::string_view manager)
{
    if (manager == "apt")
    {
        return Scheme::Debian;
    }

    if (manager == "dnf" || manager == "yum" || manager == "zypper")
    {
        return Scheme::Rpm;
    }

    return std::nullopt;
}

bool PackageVersion::valid(Scheme s, std::string_view v)
{
    return s == Scheme::Debian ? Debian::parts(v).has_value() : Rpm::parts(v).has_value();
}

std::optional<int> PackageVersion::compare(Scheme s, std::string_view a, std::string_view b)
{
    return s == Scheme::Debian ? compareAs<Debian>(a, b) : compareAs<Rpm>(a, b);
}

} // namespace updraft::fleet

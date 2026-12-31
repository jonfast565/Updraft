#include "FileTrust.h"

#include "updraft/base/Platform.h"

namespace updraft::ws
{

bool FileTrust::apply(boost::asio::ssl::context& ctx, const std::string& host)
{
    boost::system::error_code error;

    const std::string roots = base::Platform::rootCertificates();
    if (roots.empty())
    {
        ctx.set_default_verify_paths(error);
    }
    else
    {
        ctx.add_certificate_authority(boost::asio::buffer(roots), error);
    }

    ctx.set_verify_callback(boost::asio::ssl::host_name_verification(host));
    return !error;
}

} // namespace updraft::ws

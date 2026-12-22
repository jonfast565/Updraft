#pragma once
// The Windows publisher signature (Authenticode) embedded in an .exe or .msi: valid, trusted, not revoked, and by whom.

#include <string>
#include <vector>

namespace updraft::agent {

class Authenticode {
public:
    // "" when `file` carries a valid signature by exactly `subject`: the certificate's common name ("Example GmbH"), or
    // its whole subject as Windows prints it ("CN=Example GmbH, O=..., C=DE"). Otherwise why not.
    static std::string check(const std::string &file, const std::string &subject);
};

} // namespace updraft::agent

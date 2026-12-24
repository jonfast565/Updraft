#pragma once
#include <string>
#include <vector>

// `updraftctl key rotation ...` and `updraftctl key restore`: replacing the signing key step by step (libs/rotation), so that a
// timer can do it where no console runs.
class RotationCommand {
public:
    static bool handles(const std::vector<std::string> &args);   // the arguments after "key"
    static int run(const std::vector<std::string> &args);
};

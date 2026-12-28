// Stands in for a service of Updraft in tst_own_parts: runs for as many milliseconds as the file "lasts" beside it
// says.
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

int main(int, char** argv)
{
    const std::string self = argv[0];
    int ms = 0;

    std::ifstream(self.substr(0, self.find_last_of("/\\")) + "/lasts") >> ms;
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    return 0;
}

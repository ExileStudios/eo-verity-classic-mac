// The form generator alone (verity-clientdev dfm2cpp, tools/client/Dfm.cpp), for build.sh: the Retro68 container
// builds it with its host compiler, without the rest of verity-clientdev and its tool library.
#include "Dfm.h"

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    try {
        return verity::clientdev::dfm::Command(std::vector<std::string>(argv + 1, argv + argc));
    } catch (const std::exception& error) {
        std::fprintf(stderr, "dfm2cpp: %s\n", error.what());
        return 1;
    }
}

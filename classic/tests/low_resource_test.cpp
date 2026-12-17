#include <classic/LowResource.h>

#include "../mac/src/Settings.h"

#include <cassert>
#include <vector>

int main()
{
    using namespace classic;
    constexpr unsigned long mb = 1024 * 1024;
    assert(NeedsLowResource(8000000, 4 * mb, 3328 * 1024, true));
    assert(!NeedsLowResource(333000000, 512 * mb, 24 * mb, false));
    assert(NeedsLowResource(100000000, 32 * mb, 20 * mb, false));
    assert(!NeedsLowResource(100000001, 32 * mb, 20 * mb, true));
    assert(NeedsLowResource(200000000, 32 * mb - 1, 20 * mb, false));
    assert(NeedsLowResource(200000000, 64 * mb, 20 * mb - 1, false));
    assert(NeedsLowResource(0, 0, 0, true));
    assert(!NeedsLowResource(0, 0, 0, false));

    verity::classic::Settings settings;
    settings.line = "direct:Game.example.org:8078";
    assert(settings.EndpointHost() == "Game.example.org");
    settings.line = "tcp:192.0.2.1:47400";
    assert(settings.EndpointHost() == "192.0.2.1");
    settings.line = "direct";
    assert(settings.EndpointHost().empty());
    settings.line = "direct:missing-port";
    assert(settings.EndpointHost().empty());
}

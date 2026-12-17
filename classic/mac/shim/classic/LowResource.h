#pragma once

namespace classic {

// Unknown memory readings are not zero-sized machines. Pre-Gestalt Macs have no clock selector.
constexpr bool NeedsLowResource(unsigned long hz, unsigned long ram, unsigned long partition, bool slow_fallback)
{
    return (hz ? hz <= 100000000UL : slow_fallback) || (ram && ram < 32UL * 1024 * 1024) ||
           (partition && partition < 20UL * 1024 * 1024);
}

#if defined(VERITY_MONO_SURFACES)
constexpr bool LowResource()
{
    return true;
}
#else
bool LowResource();
#endif

} // namespace classic

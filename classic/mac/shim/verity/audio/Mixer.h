#pragma once

#if defined(VERITY_MONO_SURFACES)
#include <classic/MonoMixer.h>
#else
#include_next <verity/audio/Mixer.h>
#endif

/*
 * modules_lazy.c - Clean-room module layout table for Watch_Dogs Lazy JIT builds.
 * Loads Watch_Dogs Win64 PE modules from the user's PC copy at runtime.
 */
#ifdef W64_LAZY_JIT
#include "w64_gen.h"

static const uint32_t k_zero_disp = 0;

const w64_modspec_t w64_modspecs[] = {
    { "watch_dogs",        "bin/watch_dogs.exe",        0x140000000ull, NULL, &k_zero_disp, NULL, 0 },
    { "Disrupt_b64",       "bin/Disrupt_b64.dll",       0x180000000ull, NULL, &k_zero_disp, NULL, 0 },
    { "bink2w64",          "bin/bink2w64.dll",          0x188000000ull, NULL, &k_zero_disp, NULL, 0 },
    { "GFSDK_SSAO.win64",  "bin/GFSDK_SSAO.win64.dll",  0x189000000ull, NULL, &k_zero_disp, NULL, 0 },
    { "GFSDK_TXAA.win64",  "bin/GFSDK_TXAA.win64.dll",  0x18A000000ull, NULL, &k_zero_disp, NULL, 0 },
    { "systemdetection64", "bin/systemdetection64.dll", 0x18B000000ull, NULL, &k_zero_disp, NULL, 0 },
};

const int w64_nmodspecs = (int)(sizeof(w64_modspecs) / sizeof(w64_modspecs[0]));
#endif /* W64_LAZY_JIT */

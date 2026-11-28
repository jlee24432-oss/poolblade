// Four numbers at a time. Intel's SSE2 as it is; on ARM (Apple Silicon) the same names through sse2neon.h, a single
// MIT-licensed header that has to be fetched into deps/sse2neon first (docs/MAC_PORT_PLAN.md).
#pragma once
#if defined(__aarch64__) || defined(_M_ARM64)
    // the header warns about an old GCC when it meets Clang, which gives the same version number
    #if defined(__clang__)
        #pragma clang diagnostic push
        #pragma clang diagnostic ignored "-W#warnings"
    #endif
    #include <sse2neon.h>
    #if defined(__clang__)
        #pragma clang diagnostic pop
    #endif
#else
    #include <emmintrin.h>
#endif

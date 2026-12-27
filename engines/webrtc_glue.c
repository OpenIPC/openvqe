/* SPDX-License-Identifier: BSD-3-Clause
 * What the WebRTC C cores expect from the C++ parts left out. */
#include "webrtc/system_wrappers/include/cpu_features_wrapper.h"
static int info(CPUFeature f) {
#if defined(__SSE2__)
    return f == kSSE2;
#else
    (void)f;
    return 0;
#endif
}
WebRtc_CPUInfo WebRtc_GetCPUInfo = info;
WebRtc_CPUInfo WebRtc_GetCPUInfoNoASM = info;

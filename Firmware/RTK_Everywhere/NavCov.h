#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

// UBX-NAV-COV v0, little-endian on ESP32. The UART parser verifies the UBX checksum.
struct NavCov
{
    static constexpr uint32_t weekMs = 604800000;
    uint32_t receivedMs = 0;
    uint32_t tow = 0;
    float rms = 0;

    static NavCov decode(const uint8_t *p, size_t length, uint32_t now)
    {
        NavCov sample;
        if (p == nullptr || length != 64 || p[4] != 0 || p[5] != 1)
            return sample;
        float nn, ne, ee;
        memcpy(&sample.tow, p, 4);
        memcpy(&nn, p + 16, 4);
        memcpy(&ne, p + 20, 4);
        memcpy(&ee, p + 28, 4);
        const float sum = nn + ee;
        if (sample.tow >= weekMs || !isfinite(sum) || !isfinite(ne) || nn < 0 ||
            ee < 0 || sum <= 0 || double(ne) * ne > double(nn) * ee)
            return {};
        sample.receivedMs = now;
        sample.rms = sqrtf(sum);
        return sample;
    }

    bool fresh(uint32_t now, uint32_t hpTow) const
    {
        // Allow adjacent epochs and the GPS week boundary.
        const uint32_t delta = tow > hpTow ? tow - hpTow : hpTow - tow;
        return rms > 0 && now - receivedMs < 2000 && hpTow < weekMs &&
               (delta <= 1000 || delta >= weekMs - 1000);
    }
};

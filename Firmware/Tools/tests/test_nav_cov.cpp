#include "../../RTK_Everywhere/NavCov.h"
#include <cassert>

int main()
{
    uint8_t payload[64] = {};
    uint32_t tow = 100;
    float nn = 9e-6f, ee = 16e-6f;
    memcpy(payload, &tow, 4);
    memcpy(payload + 16, &nn, 4);
    memcpy(payload + 28, &ee, 4);
    auto decode = [&]() { return NavCov::decode(payload, sizeof(payload), UINT32_MAX - 99); };
    assert(!NavCov::decode(nullptr, 64, 0).rms);
    assert(!decode().rms);
    payload[5] = 1;
    NavCov sample = decode();
    assert(fabsf(sample.rms - 0.005f) < 1e-8f);
    assert(sample.fresh(50, 604799850));
    assert(sample.fresh(1899, tow));
    assert(!sample.fresh(1900, tow));
    assert(sample.fresh(50, 1100));
    assert(!sample.fresh(50, 1101));
    assert(!sample.fresh(50, 604799099));
    uint32_t invalidTow = 604800000;
    memcpy(payload, &invalidTow, 4);
    assert(!decode().rms);
    memcpy(payload, &tow, 4);
    assert(!sample.fresh(50, UINT32_MAX));
    assert(!NavCov::decode(payload, 63, 0).rms);
    payload[4] = 1;
    assert(!decode().rms);
    payload[4] = 0;
    float ne = 0.1f;
    memcpy(payload + 20, &ne, 4);
    assert(!decode().rms);
    memset(payload + 16, 0, 24);
    assert(!decode().rms);
    memcpy(payload + 28, &ee, 4);
    const float invalid[] = {-1e-6f, NAN, INFINITY};
    for (float value : invalid)
    {
        memcpy(payload + 16, &value, 4);
        assert(!decode().rms);
    }
}

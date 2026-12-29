// Host-only RTP timeline checks. No transport, codec, secrets or audio.
#include "p4_loss.hpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace p4_audio;
    const Stamp before{0xfffffc40u, 65535, true};
    assert(missing({}, before, 480) == 0);
    assert(missing(before, {}, 480) == 0);
    for (unsigned frames = 1; frames <= 13; ++frames) {
        Stamp after{uint32_t(before.timestamp + (frames+1) * 960u),
                    uint16_t(before.sequence + frames+1), true};
        assert(missing(before, after, 480) == (frames <= 12 ? frames : 0));
        assert(missing(before, after, 960) == 0);
        assert(missing(after, before, 480) == 0);
        after.timestamp += 960;
        assert(missing(before, after, 480) == 0);
    }
    assert(!missing(before, before, 480));
    assert(!missing(before, {0,0,true}, 480));
    assert(!missing(before, {48000,0,true}, 480));  // discontinuous transmission
    puts("PASS RTP wrap, missing packets, DTX, discontinuities and 240 ms cap");
}

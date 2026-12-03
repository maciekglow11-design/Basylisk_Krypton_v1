#include "ocds.h"

#include <algorithm>
#include <climits>

namespace Krypton::OCDS {

Decision select(Candidate* c, std::size_t count, int delta, int volatilityPct) {
    Decision d;
    if (count == 0)
        return d;

    d.bestBound = INT_MIN;
    for (std::size_t i = 0; i < count; ++i) {
        c[i].bound = lower_bound(c[i].score, c[i].verify, c[i].swing, volatilityPct);
        d.bestBound = std::max(d.bestBound, c[i].bound);
    }

    const int floor = d.bestBound - std::max(0, delta);
    for (std::size_t i = 0; i < count; ++i) {
        c[i].certified = c[i].bound >= floor;
        if (c[i].certified) {
            ++d.certified;
            if (d.index < 0)
                d.index = int(i);
        }
    }
    return d;
}

} // namespace Krypton::OCDS

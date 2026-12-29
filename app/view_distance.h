// Kessen III, setting view_distance (off by default): a longer far distance on the battlefields that have a short one.
// The game keeps one byte per map (x 100 world units): 25,000 on the first, 20,000 on the second, 15,000 on the
// others checked. 25,000 already fills the ground builder's 128 blocks at 16:9, so it stays (docs/plan.md).
#pragma once

namespace kessen3
{
    // The distance the game read from its table -> the one to use.
    inline float fartherView(float gameFar)
    {
        if (gameFar == 15000.0f)
            return 20000.0f;
        if (gameFar == 20000.0f)
            return 23000.0f;
        return gameFar;
    }
}

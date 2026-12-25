// Kessen III: which terrain blocks to give up when the visible list is longer than the game can draw.
// FUN_00296a70 turns the list into ground cells and stops at 2048 (128 blocks of 16); the rest is not drawn. A
// wider view than 4:3 makes longer lists, and the list ends with blocks near the camera (docs/plan.md "Blue ground").
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <vector>

namespace kessen3
{
    // entries: `count` pairs of int16 (block X, block Z). If count > limit, the count-limit blocks farthest from the
    // camera (world x, z; a block is 2000 units) move to the end. Both groups keep their order. True if the list was over the limit.
    inline bool nearestFirst(uint8_t *entries, size_t count, size_t limit, float camX, float camZ)
    {
        if (count <= limit)
            return false;
        std::vector<uint32_t> list(count);
        std::memcpy(list.data(), entries, count * 4);
        std::vector<float> distance(count);
        for (size_t i = 0; i < count; ++i)
        {
            int16_t b[2];
            std::memcpy(b, &list[i], 4);
            const float dx = (b[0] + 0.5f) * 2000.0f - camX, dz = (b[1] + 0.5f) * 2000.0f - camZ;
            distance[i] = dx * dx + dz * dz;
        }
        std::vector<size_t> order(count);
        std::iota(order.begin(), order.end(), size_t{0});
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return distance[a] < distance[b]; });
        std::vector<char> drop(count, 0);
        for (size_t i = limit; i < count; ++i)
            drop[order[i]] = 1;
        size_t out = 0;
        for (int pass = 0; pass < 2; ++pass)
            for (size_t i = 0; i < count; ++i)
                if (drop[i] == pass)
                    std::memcpy(entries + 4 * out++, &list[i], 4);
        return true;
    }
}

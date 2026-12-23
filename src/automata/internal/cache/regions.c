#include "automata/internal/cache/regions.h"
#include "automata/internal/util.h"

#include <stdlib.h>

// the representative of a cell's group (with path halving)
static size_t root(size_t *parent, size_t i)
{
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}


/*
    Union find over the footprint: every cell is joined with every footprint cell at most 2
    away in both directions (the 24 cells of the 5 x 5 square around it). While joining, the
    map holds each cell's index in the footprint; afterwards every group gets a number, in the
    order its first cell was given, and the map holds each cell's region number instead.
*/
bool regions_group(regions_t *regions, const world_t *world, const pos_t *footprint, size_t count)
{
    hmap_clear(&regions->region);
    regions->count = 0;
    size_t *parent = reserve(regions->parent, &regions->parent_cap, count + 1, sizeof *parent);
    if (parent == nullptr) return false;
    regions->parent = parent;
    size_t *number = reserve(regions->number, &regions->number_cap, count + 1, sizeof *number);
    if (number == nullptr) return false;
    regions->number = number;

    for (size_t i = 0; i < count; i++) {
        parent[i] = i;
        number[i] = SIZE_MAX;
        if (!hmap_put(&regions->region, pos_key(footprint[i]), i)) return false;
    }
    for (size_t i = 0; i < count; i++) {
        for (int dy = -2; dy <= 2; dy++) {
            for (int dx = -2; dx <= 2; dx++) {
                pos_t near = world_wrap(world, (pos_t){ footprint[i].x + (coord_t)dx, footprint[i].y + (coord_t)dy });
                uint64_t j;
                if (!hmap_get(&regions->region, pos_key(near), &j)) continue;
                size_t a = root(parent, i), b = root(parent, (size_t)j);
                if (a != b) parent[a] = b;
            }
        }
    }

    for (size_t i = 0; i < count; i++) {
        size_t r = root(parent, i);
        if (number[r] == SIZE_MAX) {
            size_t *grown = reserve(regions->sizes, &regions->sizes_cap, regions->count + 1, sizeof *grown);
            if (grown == nullptr) return false;
            regions->sizes = grown;
            regions->sizes[regions->count] = 0;
            number[r] = regions->count++;
        }
        regions->sizes[number[r]]++;
        if (!hmap_put(&regions->region, pos_key(footprint[i]), number[r])) return false;
    }
    return true;
}


bool regions_find(const regions_t *regions, pos_t pos, size_t *region)
{
    uint64_t value;
    if (!hmap_get(&regions->region, pos_key(pos), &value)) return false;
    if (region != nullptr) *region = (size_t)value;
    return true;
}


void regions_free(regions_t *regions)
{
    hmap_free(&regions->region);
    free(regions->sizes);
    free(regions->parent);
    free(regions->number);
    *regions = (regions_t){ 0 };
}

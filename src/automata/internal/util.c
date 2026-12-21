#include "automata/internal/util.h"

#include <stdlib.h>


void *reserve(void *items, size_t *cap, size_t need, size_t item_size)
{
    if (need <= *cap) return items;
    size_t cap_new = *cap == 0 ? 64 : *cap;
    while (cap_new < need) cap_new *= 2;
    void *grown = realloc(items, cap_new * item_size);
    if (grown != nullptr) *cap = cap_new;
    return grown;
}

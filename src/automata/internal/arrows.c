#include "automata/internal/arrows.h"


// sums cannot overflow (see the file overview in arrows.h)
void arrows_add(arrows_t *arrows, dir_t dir, arrow_weight_t weight)
{
    arrow_total_t *total = &arrows->total[dir];
    if (weight.immovable) {
        total->immovable = true;
        // resolve no longer cares about finite fields
        return;
    }
    total->heavy += weight.cost.heavy;
    total->light += weight.cost.light;
}


/*
    The net pull along one axis: the total of one direction minus the total of the opposite
    one. An immovable total on only one side makes the net infinite toward that side;
    immovable totals on both sides cancel, and the net is zero.

    A finite net is kept as two signed differences, one per field, and like a cost it is read
    heavy field first: its sign is the sign of the heavy difference, or of the light difference
    when the heavy one is zero. So "one heavy minus a thousand light" is positive.
*/
typedef struct {
    int infinite;                   // +1 or -1 toward that side, 0 for a finite net
    signed _BitInt(128) heavy;      // the finite net, heavy tiles
    signed _BitInt(128) light;      // the finite net, light tiles
} net_t;


static net_t axis_net(const arrow_total_t *forward, const arrow_total_t *backward)
{
    if (forward->immovable != backward->immovable) return (net_t){ .infinite = forward->immovable ? 1 : -1 };
    if (forward->immovable) return (net_t){ 0 };
    return (net_t){
        .heavy = (signed _BitInt(128))forward->heavy - (signed _BitInt(128))backward->heavy,
        .light = (signed _BitInt(128))forward->light - (signed _BitInt(128))backward->light,
    };
}


// -1, 0 or +1: which side of the axis the net points to
static int net_sign(net_t net)
{
    if (net.infinite != 0) return net.infinite;
    if (net.heavy != 0) return net.heavy > 0 ? 1 : -1;
    if (net.light != 0) return net.light > 0 ? 1 : -1;
    return 0;
}


static int net_compare_strength(net_t a, net_t b)
{
    // an infinite net is stronger than any finite one, and two infinite nets are equal
    if (a.infinite != 0 || b.infinite != 0) return (a.infinite != 0) - (b.infinite != 0);

    // two finite ones are turned to point the same way, then decided based on heavy then light field
    if (net_sign(a) < 0) a = (net_t){ .heavy = -a.heavy, .light = -a.light };
    if (net_sign(b) < 0) b = (net_t){ .heavy = -b.heavy, .light = -b.light };
    if (a.heavy != b.heavy) return a.heavy < b.heavy ? -1 : 1;
    if (a.light != b.light) return a.light < b.light ? -1 : 1;
    return 0;
}


bool arrows_resolve(const arrows_t *arrows, dir_t *wish)
{
    net_t horizontal = axis_net(&arrows->total[DIR_RIGHT], &arrows->total[DIR_LEFT]);
    net_t vertical = axis_net(&arrows->total[DIR_DOWN], &arrows->total[DIR_UP]);

    int stronger = net_compare_strength(horizontal, vertical);
    if (stronger == 0) return false; // equal pull on both axes (both zero, or a diagonal) means not moving
    if (stronger > 0) *wish = net_sign(horizontal) > 0 ? DIR_RIGHT : DIR_LEFT;
    else              *wish = net_sign(vertical) > 0 ? DIR_DOWN : DIR_UP;
    return true;
}

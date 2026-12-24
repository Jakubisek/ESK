#include "render/status.h"

#include <stdio.h>

void status_clear(status_t *status)
{
    status->count = 0;
    status->segment_count = 0;
    status->text_len = 0;
}


// a line's segments are the next ones in the shared array, so a new line starts where they end
void status_line(status_t *status)
{
    if (status->count == STATUS_LINES) return;
    status->lines[status->count++] = (status_line_t){ .segments = &status->segments[status->segment_count], .count = 0 };
}


void status_add(status_t *status, style_t style, const char *format, ...)
{
    if (status->count == 0) status_line(status);
    if (status->segment_count == STATUS_SEGMENTS || status->text_len + 1 >= sizeof status->text) return;
    char *text = &status->text[status->text_len];
    size_t room = sizeof status->text - status->text_len;
    va_list args;
    va_start(args, format);
    int len = vsnprintf(text, room, format, args);
    va_end(args);
    if (len < 0) return;
    status->text_len += (size_t)len < room ? (size_t)len + 1 : room;
    status->segments[status->segment_count++] = (segment_t){ .style = style, .text = text };
    status->lines[status->count - 1].count++;
}


void status_add_tile(status_t *status, tile_t tile)
{
    if (status->count == 0) status_line(status);
    if (status->segment_count == STATUS_SEGMENTS) return;
    status->segments[status->segment_count++] = (segment_t){ .style = STYLE_TILE, .text = "", .tile = tile };
    status->lines[status->count - 1].count++;
}

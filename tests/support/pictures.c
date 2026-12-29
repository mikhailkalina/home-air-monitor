// SPDX-License-Identifier: Apache-2.0

#include "pictures.h"

#include <string.h>

#include "hac_test.h"

#define SIDE_MAX 256  // an icon's and a glyph's sides are bytes
#define NEIGHBOURS_BY_SIDES 4u
#define NEIGHBOURS_BY_CORNERS_TOO 8u

typedef struct {
    int16_t x;
    int16_t y;
} at_t;

static bool g_seen[SIDE_MAX][SIDE_MAX];
static at_t g_to_visit[SIDE_MAX * SIDE_MAX];

icon_t picture_of_character(const font_t *font, uint32_t codepoint)
{
    const font_glyph_t *glyph = font_glyph(font, codepoint);
    if (glyph == NULL) {
        return (icon_t){0};
    }
    return (icon_t){.width = glyph->width,
                    .height = glyph->height,
                    .bits = font->bitmap_data + glyph->bitmap_offset};
}

bool picture_has(const icon_t *picture, int32_t x, int32_t y)
{
    const uint8_t byte = picture->bits[y * ((picture->width + 7) / 8) + x / 8];
    return ((byte >> (7 - x % 8)) & 1u) != 0u;
}

int32_t picture_uneven_across(const icon_t *picture)
{
    int32_t uneven = 0;
    for (int32_t y = 0; y < picture->height; ++y) {
        for (int32_t x = 0; x < picture->width; ++x) {
            uneven += picture_has(picture, x, y) != picture_has(picture, picture->width - 1 - x, y);
        }
    }
    return uneven;
}

int32_t picture_uneven_down(const icon_t *picture)
{
    int32_t uneven = 0;
    for (int32_t y = 0; y < picture->height; ++y) {
        for (int32_t x = 0; x < picture->width; ++x) {
            uneven +=
                picture_has(picture, x, y) != picture_has(picture, x, picture->height - 1 - y);
        }
    }
    return uneven;
}

static bool is_new(const icon_t *picture, int32_t x, int32_t y, bool ink)
{
    return x >= 0 && y >= 0 && x < picture->width && y < picture->height && !g_seen[y][x] &&
           picture_has(picture, x, y) == ink;
}

// All that hangs together with (x, y), which is new.
static shape_t shape_from(const icon_t *picture, int32_t x, int32_t y, bool ink, size_t neighbours)
{
    static const at_t k_steps[] = {{1, 0}, {-1, 0}, {0, 1},  {0, -1},
                                   {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    int32_t left = x;
    int32_t right = x;
    int32_t bottom = y;
    int32_t pixels = 0;
    size_t waiting = 0u;
    g_seen[y][x] = true;
    g_to_visit[waiting++] = (at_t){(int16_t)x, (int16_t)y};
    while (waiting > 0u) {
        const at_t at = g_to_visit[--waiting];
        ++pixels;
        left = (at.x < left) ? at.x : left;
        right = (at.x > right) ? at.x : right;
        bottom = (at.y > bottom) ? at.y : bottom;
        for (size_t i = 0u; i < neighbours; ++i) {
            const at_t next = {(int16_t)(at.x + k_steps[i].x), (int16_t)(at.y + k_steps[i].y)};
            if (is_new(picture, next.x, next.y, ink)) {
                g_seen[next.y][next.x] = true;
                g_to_visit[waiting++] = next;
            }
        }
    }
    return (shape_t){left, y, right - left + 1, bottom - y + 1, pixels};
}

static bool is_at_the_edge(const icon_t *picture, const shape_t *shape)
{
    return shape->x == 0 || shape->y == 0 || shape->x + shape->w == picture->width ||
           shape->y + shape->h == picture->height;
}

static int32_t find(const icon_t *picture, bool ink, size_t neighbours, shape_t *found)
{
    int32_t count = 0;
    memset(g_seen, 0, sizeof(g_seen));
    memset(found, 0, PICTURE_SHAPES_MAX * sizeof(*found));
    for (int32_t y = 0; y < picture->height; ++y) {
        for (int32_t x = 0; x < picture->width; ++x) {
            if (!is_new(picture, x, y, ink)) {
                continue;
            }
            const shape_t shape = shape_from(picture, x, y, ink, neighbours);
            if (!ink && is_at_the_edge(picture, &shape)) {
                continue;  // no hole: there is a way out
            }
            HAC_CHECK(count < PICTURE_SHAPES_MAX);
            if (count < PICTURE_SHAPES_MAX) {
                found[count++] = shape;
            }
        }
    }
    return count;
}

int32_t picture_shapes(const icon_t *picture, shape_t shapes[PICTURE_SHAPES_MAX])
{
    return find(picture, true, NEIGHBOURS_BY_CORNERS_TOO, shapes);
}

int32_t picture_holes(const icon_t *picture, shape_t holes[PICTURE_SHAPES_MAX])
{
    return find(picture, false, NEIGHBOURS_BY_SIDES, holes);
}

bool picture_boxes_alike(const icon_t *picture, const shape_t *one, const shape_t *other)
{
    if (one->w != other->w || one->h != other->h) {
        return false;
    }
    for (int32_t y = 0; y < one->h; ++y) {
        for (int32_t x = 0; x < one->w; ++x) {
            if (picture_has(picture, one->x + x, one->y + y) !=
                picture_has(picture, other->x + x, other->y + y)) {
                return false;
            }
        }
    }
    return true;
}

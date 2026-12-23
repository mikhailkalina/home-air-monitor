// SPDX-License-Identifier: Apache-2.0
//
// framebuffer_t owns no memory and does no drawing of its own; what has to be
// pinned down here is the packing (which nibble/bit is which pixel), the
// bounds clipping, and the dirty-rect bookkeeping that gfx.c and, later, a
// display adapter both rely on.

#include "frame/framebuffer.h"
#include "hac_test.h"

// --- sizing ------------------------------------------------------------

static void required_size_packs_two_gray4_pixels_per_byte(void)
{
    HAC_CHECK_EQ_U64(framebuffer_required_size(4, 2, PIXFMT_GRAY4), 4u);  // 2 bytes/row * 2 rows
    HAC_CHECK_EQ_U64(framebuffer_required_size(5, 2, PIXFMT_GRAY4), 6u);  // odd width rounds up
    HAC_CHECK_EQ_U64(framebuffer_required_size(1, 1, PIXFMT_GRAY4), 1u);
    HAC_CHECK_EQ_U64(framebuffer_required_size(0, 5, PIXFMT_GRAY4), 0u);
}

static void required_size_packs_eight_mono1_pixels_per_byte(void)
{
    HAC_CHECK_EQ_U64(framebuffer_required_size(8, 2, PIXFMT_MONO1), 2u);
    HAC_CHECK_EQ_U64(framebuffer_required_size(9, 2, PIXFMT_MONO1),
                     4u);  // rounds up to 2 bytes/row
    HAC_CHECK_EQ_U64(framebuffer_required_size(1, 1, PIXFMT_MONO1), 1u);
}

// --- init ----------------------------------------------------------------

static void init_wraps_a_correctly_sized_buffer(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    HAC_CHECK_EQ_INT(fb.width, 4);
    HAC_CHECK_EQ_INT(fb.height, 2);
    HAC_CHECK_EQ_U64(fb.stride, 2u);
    HAC_CHECK(fb.pixels == storage);
    HAC_CHECK(!fb.dirty);
}

static void init_leaves_a_zero_sized_buffer_on_a_too_small_backing_store(void)
{
    uint8_t storage[3] = {0};  // one byte short of the 4 required
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    HAC_CHECK_EQ_INT(fb.width, 0);
    HAC_CHECK_EQ_INT(fb.height, 0);
    HAC_CHECK(fb.pixels == NULL);

    // Every later call clips to nothing instead of touching `storage`.
    framebuffer_set_pixel(&fb, 0, 0, 5);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), 0);
    HAC_CHECK(!fb.dirty);
}

static void init_leaves_a_zero_sized_buffer_on_a_null_backing_store(void)
{
    framebuffer_t fb;
    framebuffer_init(&fb, NULL, 0, 4, 2, PIXFMT_GRAY4);

    HAC_CHECK(fb.pixels == NULL);
    framebuffer_set_pixel(&fb, 0, 0, 5);  // must not crash
    HAC_CHECK(!fb.dirty);
}

// --- GRAY4 packing -------------------------------------------------------

static void gray4_even_and_odd_pixels_share_a_byte_independently(void)
{
    uint8_t storage[1] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 2, 1, PIXFMT_GRAY4);

    // x=0 is even, so it lands in the LOW nibble: the ED047TC1 order, see
    // the packing note in framebuffer.h.
    framebuffer_set_pixel(&fb, 0, 0, 0xA);  // low nibble
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), 0xA);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 1, 0), 0x0);  // untouched
    HAC_CHECK_EQ_INT(storage[0], 0x0A);

    framebuffer_set_pixel(&fb, 1, 0, 0x5);                    // high nibble
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), 0xA);  // survives the neighbour write
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 1, 0), 0x5);
    HAC_CHECK_EQ_INT(storage[0], 0x5A);
}

static void gray4_value_is_masked_to_four_bits(void)
{
    uint8_t storage[1] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 1, 1, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 0, 0, 0xFF);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), 0x0F);
}

// --- MONO1 packing ---------------------------------------------------------

static void mono1_packs_msb_first(void)
{
    uint8_t storage[1] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 1, PIXFMT_MONO1);

    framebuffer_set_pixel(&fb, 0, 0, 1);  // bit 0x80
    framebuffer_set_pixel(&fb, 7, 0, 1);  // bit 0x01
    HAC_CHECK_EQ_INT(storage[0], 0x81);

    for (int32_t x = 1; x < 7; ++x) {
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, 0), 0);
    }
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), 1);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 7, 0), 1);
}

static void mono1_clearing_a_bit_leaves_its_neighbours_alone(void)
{
    uint8_t storage[1] = {0xFF};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 1, PIXFMT_MONO1);

    framebuffer_set_pixel(&fb, 3, 0, 0);
    HAC_CHECK_EQ_INT(storage[0], 0xEF);
}

// --- bounds clipping -------------------------------------------------------

static void out_of_range_coordinates_are_a_silent_no_op(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, -1, 0, 0xF);
    framebuffer_set_pixel(&fb, 0, -1, 0xF);
    framebuffer_set_pixel(&fb, 4, 0, 0xF);
    framebuffer_set_pixel(&fb, 0, 2, 0xF);

    HAC_CHECK(!fb.dirty);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, -1, 0), 0);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 4, 0), 0);
}

// --- clear -----------------------------------------------------------------

static void clear_fills_every_pixel_and_marks_the_whole_buffer_dirty(void)
{
    uint8_t storage[4] = {0};  // 4x2 GRAY4
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    framebuffer_clear(&fb, 0x3);

    for (int32_t y = 0; y < 2; ++y) {
        for (int32_t x = 0; x < 4; ++x) {
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, y), 0x3);
        }
    }

    HAC_CHECK(fb.dirty);
    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 0);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 0);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 4);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 2);
}

static void clear_on_mono1_treats_any_nonzero_value_as_set(void)
{
    uint8_t storage[1] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 1, PIXFMT_MONO1);

    framebuffer_clear(&fb, 7);  // nonzero, not just 1
    HAC_CHECK_EQ_INT(storage[0], 0xFF);
}

// --- dirty-rect tracking -----------------------------------------------

static void a_fresh_framebuffer_is_not_dirty(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    HAC_CHECK(!fb.dirty);
}

static void the_first_write_makes_a_one_pixel_dirty_rect(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 2, 1, 5);

    HAC_CHECK(fb.dirty);
    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 2);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 1);
}

static void the_dirty_rect_widens_to_the_bounding_box_of_every_write(void)
{
    uint8_t storage[50];  // 10x10 GRAY4: 5 bytes/row * 10 rows
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 10, 10, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 5, 5, 1);
    framebuffer_set_pixel(&fb, 2, 8, 1);
    framebuffer_set_pixel(&fb, 7, 3, 1);

    // Bounding box of (5,5), (2,8), (7,3): x in [2,8), y in [3,9).
    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 2);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 3);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 6);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 6);
}

static void writing_the_same_pixel_twice_does_not_widen_the_rect(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 1, 1, 1);
    framebuffer_set_pixel(&fb, 1, 1, 2);

    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 1);
}

static void reset_dirty_clears_the_flag_and_rect(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 1, 1, 1);
    framebuffer_reset_dirty(&fb);

    HAC_CHECK(!fb.dirty);

    // A write after reset starts a fresh, tight bounding box rather than
    // resuming the one before the reset.
    framebuffer_set_pixel(&fb, 3, 0, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 3);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 0);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 1);
}

// An out-of-range write must not be able to touch the dirty rect at all,
// since it never touches a pixel either.
static void out_of_range_writes_do_not_affect_the_dirty_rect(void)
{
    uint8_t storage[4] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 4, 2, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 1, 1, 1);
    framebuffer_set_pixel(&fb, 100, 100, 1);

    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 1);
}

// --- marking an area dirty -------------------------------------------

static void mark_dirty_on_a_clean_buffer_reports_exactly_the_area(void)
{
    uint8_t storage[20] = {0};  // 8x5 GRAY4
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 5, PIXFMT_GRAY4);

    const rect_t area = {.x = 2, .y = 1, .w = 3, .h = 2};
    framebuffer_mark_dirty(&fb, &area);

    HAC_CHECK(fb.dirty);
    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 2);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 3);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 2);
}

static void mark_dirty_grows_an_existing_rect_to_the_bounding_box(void)
{
    uint8_t storage[20] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 5, PIXFMT_GRAY4);

    framebuffer_set_pixel(&fb, 6, 0, 1);
    const rect_t area = {.x = 1, .y = 3, .w = 2, .h = 1};
    framebuffer_mark_dirty(&fb, &area);

    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 1);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 0);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 6);  // columns 1..6
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 4);  // rows 0..3
}

static void mark_dirty_clips_to_the_buffer(void)
{
    uint8_t storage[20] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 5, PIXFMT_GRAY4);

    const rect_t area = {.x = 5, .y = 2, .w = 100, .h = 100};
    framebuffer_mark_dirty(&fb, &area);

    HAC_CHECK_EQ_INT(fb.dirty_rect.x, 5);
    HAC_CHECK_EQ_INT(fb.dirty_rect.y, 2);
    HAC_CHECK_EQ_INT(fb.dirty_rect.w, 3);
    HAC_CHECK_EQ_INT(fb.dirty_rect.h, 3);
}

static void mark_dirty_ignores_an_empty_or_off_buffer_area(void)
{
    uint8_t storage[20] = {0};
    framebuffer_t fb;
    framebuffer_init(&fb, storage, sizeof(storage), 8, 5, PIXFMT_GRAY4);

    const rect_t empty = {.x = 1, .y = 1, .w = 0, .h = 3};
    const rect_t outside = {.x = 8, .y = 0, .w = 2, .h = 2};
    framebuffer_mark_dirty(&fb, &empty);
    framebuffer_mark_dirty(&fb, &outside);
    framebuffer_mark_dirty(&fb, NULL);

    HAC_CHECK(!fb.dirty);
}

// --- diffing against a previous frame ---------------------------------
//
// framebuffer_diff_dirty_rect() is what turns "screen_home redraws
// everything every time" back into a small flush: it compares the freshly
// rendered buffer against a snapshot of what the panel last showed and
// reports only the bytes that actually differ, instead of relying on
// dirty_rect above (which correctly reports the whole panel touched, since
// screen_home_render() redraws unconditionally). All buffers below are 8x4
// GRAY4 (4 bytes/row), so pixel x and byte index line up predictably: byte
// bx covers pixels [2*bx, 2*bx+2).

#define DIFF_W 8
#define DIFF_H 4
#define DIFF_STORAGE_SIZE 16u  // 4 bytes/row * 4 rows

static void diff_pair_init(framebuffer_t *current, uint8_t *current_storage,
                           framebuffer_t *previous, uint8_t *previous_storage)
{
    framebuffer_init(current, current_storage, DIFF_STORAGE_SIZE, DIFF_W, DIFF_H, PIXFMT_GRAY4);
    framebuffer_init(previous, previous_storage, DIFF_STORAGE_SIZE, DIFF_W, DIFF_H, PIXFMT_GRAY4);
    framebuffer_clear(current, 0x3);
    framebuffer_clear(previous, 0x3);
}

static void diff_reports_no_change_as_no_dirty_rect(void)
{
    uint8_t a[DIFF_STORAGE_SIZE];
    uint8_t b[DIFF_STORAGE_SIZE];
    framebuffer_t current, previous;
    diff_pair_init(&current, a, &previous, b);

    rect_t rect;
    HAC_CHECK(!framebuffer_diff_dirty_rect(&current, &previous, &rect));
}

static void diff_reports_a_single_changed_pixel(void)
{
    uint8_t a[DIFF_STORAGE_SIZE];
    uint8_t b[DIFF_STORAGE_SIZE];
    framebuffer_t current, previous;
    diff_pair_init(&current, a, &previous, b);

    framebuffer_set_pixel(&current, 2, 2, 0x7);  // even x: alone in its byte

    rect_t rect;
    HAC_CHECK(framebuffer_diff_dirty_rect(&current, &previous, &rect));
    HAC_CHECK_EQ_INT(rect.x, 2);
    HAC_CHECK_EQ_INT(rect.y, 2);
    HAC_CHECK_EQ_INT(rect.w, 2);
    HAC_CHECK_EQ_INT(rect.h, 1);
}

static void diff_at_an_odd_x_rounds_outward_to_the_even_byte_boundary(void)
{
    uint8_t a[DIFF_STORAGE_SIZE];
    uint8_t b[DIFF_STORAGE_SIZE];
    framebuffer_t current, previous;
    diff_pair_init(&current, a, &previous, b);

    framebuffer_set_pixel(&current, 5, 1, 0x7);  // x=5 is odd; its byte also covers x=4

    rect_t rect;
    HAC_CHECK(framebuffer_diff_dirty_rect(&current, &previous, &rect));
    HAC_CHECK_EQ_INT(rect.x, 4);
    HAC_CHECK_EQ_INT(rect.y, 1);
    HAC_CHECK_EQ_INT(rect.w, 2);
    HAC_CHECK_EQ_INT(rect.h, 1);
}

static void diff_at_every_corner_spans_the_whole_buffer(void)
{
    uint8_t a[DIFF_STORAGE_SIZE];
    uint8_t b[DIFF_STORAGE_SIZE];
    framebuffer_t current, previous;
    diff_pair_init(&current, a, &previous, b);

    framebuffer_set_pixel(&current, 0, 0, 0x7);
    framebuffer_set_pixel(&current, DIFF_W - 1, 0, 0x7);
    framebuffer_set_pixel(&current, 0, DIFF_H - 1, 0x7);
    framebuffer_set_pixel(&current, DIFF_W - 1, DIFF_H - 1, 0x7);

    rect_t rect;
    HAC_CHECK(framebuffer_diff_dirty_rect(&current, &previous, &rect));
    HAC_CHECK_EQ_INT(rect.x, 0);
    HAC_CHECK_EQ_INT(rect.y, 0);
    HAC_CHECK_EQ_INT(rect.w, DIFF_W);
    HAC_CHECK_EQ_INT(rect.h, DIFF_H);
}

static void diff_spans_two_distant_changes(void)
{
    uint8_t a[DIFF_STORAGE_SIZE];
    uint8_t b[DIFF_STORAGE_SIZE];
    framebuffer_t current, previous;
    diff_pair_init(&current, a, &previous, b);

    framebuffer_set_pixel(&current, 1, 0, 0x7);  // byte 0, row 0
    framebuffer_set_pixel(&current, 4, 3, 0x7);  // byte 2, row 3

    rect_t rect;
    HAC_CHECK(framebuffer_diff_dirty_rect(&current, &previous, &rect));
    HAC_CHECK_EQ_INT(rect.x, 0);
    HAC_CHECK_EQ_INT(rect.y, 0);
    HAC_CHECK_EQ_INT(rect.w, 6);
    HAC_CHECK_EQ_INT(rect.h, 4);
}

int main(void)
{
    HAC_RUN(required_size_packs_two_gray4_pixels_per_byte);
    HAC_RUN(required_size_packs_eight_mono1_pixels_per_byte);

    HAC_RUN(init_wraps_a_correctly_sized_buffer);
    HAC_RUN(init_leaves_a_zero_sized_buffer_on_a_too_small_backing_store);
    HAC_RUN(init_leaves_a_zero_sized_buffer_on_a_null_backing_store);

    HAC_RUN(gray4_even_and_odd_pixels_share_a_byte_independently);
    HAC_RUN(gray4_value_is_masked_to_four_bits);

    HAC_RUN(mono1_packs_msb_first);
    HAC_RUN(mono1_clearing_a_bit_leaves_its_neighbours_alone);

    HAC_RUN(out_of_range_coordinates_are_a_silent_no_op);

    HAC_RUN(clear_fills_every_pixel_and_marks_the_whole_buffer_dirty);
    HAC_RUN(clear_on_mono1_treats_any_nonzero_value_as_set);

    HAC_RUN(a_fresh_framebuffer_is_not_dirty);
    HAC_RUN(the_first_write_makes_a_one_pixel_dirty_rect);
    HAC_RUN(the_dirty_rect_widens_to_the_bounding_box_of_every_write);
    HAC_RUN(writing_the_same_pixel_twice_does_not_widen_the_rect);
    HAC_RUN(reset_dirty_clears_the_flag_and_rect);
    HAC_RUN(out_of_range_writes_do_not_affect_the_dirty_rect);

    HAC_RUN(mark_dirty_on_a_clean_buffer_reports_exactly_the_area);
    HAC_RUN(mark_dirty_grows_an_existing_rect_to_the_bounding_box);
    HAC_RUN(mark_dirty_clips_to_the_buffer);
    HAC_RUN(mark_dirty_ignores_an_empty_or_off_buffer_area);

    HAC_RUN(diff_reports_no_change_as_no_dirty_rect);
    HAC_RUN(diff_reports_a_single_changed_pixel);
    HAC_RUN(diff_at_an_odd_x_rounds_outward_to_the_even_byte_boundary);
    HAC_RUN(diff_at_every_corner_spans_the_whole_buffer);
    HAC_RUN(diff_spans_two_distant_changes);

    return hac_test_summary();
}

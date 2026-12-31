// Works out how each part of the page looks: which rules count for it, and what their values mean there.
#include "page.h"
#include "font.h"
#include <stddef.h>
#include <stdio.h>

int page_age;
float root_font_size = 16;

// Many parts look the same, and styles are big. So what's the same is only kept once. Sizes are multiples of 4.
struct kept { struct kept *next; uint64_t hash; size_t size; char data[]; };
#define PLACES_FOR_KEPT (1 << 12)
static struct kept *of_page[PLACES_FOR_KEPT], *of_drawings[PLACES_FOR_KEPT], **all_kept = of_page;

// And most parts have the same rules in the same style as another one, so they get its style.
struct made { struct made *next; uint64_t hash; const struct style *around; struct style *style; int takes_more; };
static struct made *all_made[PLACES_FOR_KEPT];
static int takes_more, goes_by_room; // whether the last one takes something over that usually isn't passed on, or has units like cqw

static struct { const struct node *node; const struct style *style; uint32_t version; word pseudo; } last_hidden;  // scripts ask for one property after the other

void styles_empty(void) {
    last_hidden.node = NULL;
    pool_empty(&style_pool);
    memset(of_page, 0, sizeof of_page);
    memset(of_drawings, 0, sizeof of_drawings);
    memset(all_made, 0, sizeof all_made);
}

static uint64_t mix(uint64_t hash, uint64_t more) { return hash = (hash ^ more) * 0x9e3779b97f4a7c15, hash ^ hash >> 32; }

const void *style_keep(const void *data, size_t size) {
    uint64_t hash = size, eight;
    uint32_t four;
    for (size_t i = 0; i + 8 <= size; i += 8)
        hash = mix(hash, (memcpy(&eight, (const char *)data + i, 8), eight));
    if (size & 4)
        hash = mix(hash, (memcpy(&four, (const char *)data + size - 4, 4), four));
    struct kept **place = &all_kept[hash % PLACES_FOR_KEPT], *k = *place;
    while (k && (k->hash != hash || k->size != size || memcmp(k->data, data, size)))
        k = k->next;
    if (!k) {
        k = pool_take(&style_pool, sizeof *k + size);
        *k = (struct kept){ *place, hash, size };
        memcpy(k->data, data, size);
        *place = k;
    }
    return k->data;
}

// Names like --color, and what they stand for in a part of the page. Parts inside of it have them, too.
struct variables {
    const struct variables *around;
    int count, room;             // more than 16 have a place that comes from their name
    int alone;                   // how many of them the parts inside don't get
    struct variable { word name; struct tokens value; enum { UNKNOWN, KNOWN, HAS_OTHERS, WAITS, GOES_IN_CIRCLES } state; } items[];
};

static const struct variable *find_variable(const struct variables *v, word name) {
    for (; v; v = v->around) {
        if (v->room)
            for (uint32_t i = name; v->items[i & (v->room - 1)].name; i++)
                if (v->items[i & (v->room - 1)].name == name)
                    return &v->items[i & (v->room - 1)];
        for (int i = 0; !v->room && i < v->count; i++)
            if (v->items[i].name == name)
                return &v->items[i];
    }
    return NULL;
}

struct making {                  // a style while it's worked out
    struct style *style;
    const struct style *parent, *usual;  // usual: what everything has at first
    struct context context;
    struct node *node;
    const struct source *sources, *strong;  // all rules for it, from the weakest to the strongest, and those with "!important"
    int source_count, strong_count;
    uint64_t order;              // of the one that's used right now
    int late;                    // the font is known by now
};
static struct style usual_style;
static const struct node *FLEETING styled;  // the part that gets its style right now
static word FLEETING styled_pseudo;
static int apply(struct making *m, word property, struct tokens value);
static int is_wide(struct tokens t);
static void use(struct making *m, const struct declaration *d);
static void settle(const struct variables *all, struct variable *v);
static LIST(struct variable *) unsettled;  // names whose value is worked out right now. Each one needs the next one

// Replaces var(--name) with its value, or with what comes after the comma if there's no such name.
typedef LIST(struct token) token_list;
static int replace_variables(const struct variables *v, struct tokens t, token_list *to, int depth) {
    while (t.at < t.end) {
        const struct token *a = t.at;
        if (a->kind != FUNCTION || a->name != W_var) {
            ADD(to) = *t.at++;
            if (to->count > 5000)    // nobody needs a value with so many parts
                return 0;
            continue;
        }
        const struct token *stop = a + 1 + a->length < t.end ? a + 1 + a->length : t.end;
        struct tokens in = { a + 1, stop };
        const struct variable *found = in.at < in.end && in.at->kind == NAME ? find_variable(v, in.at->name) : NULL;
        struct tokens value = { 0 };
        const size_t before = to->count;
        int good = 0;
        page_steps(1);
        if (found && found->state == HAS_OTHERS)
            settle(v, (struct variable *)found);
        for (size_t i = unsettled.count; found && found->state >= WAITS && i > 0; i--) {  // it needs itself, so there's no value
            unsettled.items[i - 1]->state = GOES_IN_CIRCLES;
            if (unsettled.items[i - 1] == found)
                break;
        }
        if (found && found->state == KNOWN) {
            value = found->value;
        } else if (!found && in.at < in.end) {
            const struct custom *c = css_custom(in.at->name);
            value = c ? c->value : value;
        }
        if (value.at && depth < 40)
            good = replace_variables(v, value, to, depth + 1);
        if (!good) {
            to->count = before;
            css_split(&in, ',');
            if (in.at[-1].kind != MARK || in.at[-1].name != ',' || !replace_variables(v, in, to, depth + 1))
                return 0;
        }
        if (to->count > before)
            to->items[before].space |= a->space;
        t.at = stop < t.end ? stop + 1 : t.end;
    }
    return 1;
}

static struct tokens keep_tokens(token_list *list) {
    struct tokens tokens = { list->items, list->items + list->count };
    css_match(&tokens);
    const struct token *kept = style_keep(list->count ? (const void *)list->items : "", list->count * sizeof *kept);
    tokens = (struct tokens){ kept, kept + list->count };
    free(list->items);
    return tokens;
}

// The properties that only need a word, a size, a color or a number.
#define OFFSET(member) offsetof(struct style, member)
#define CHOICES(...) (const word[]){ __VA_ARGS__, 0 }
static const word outline_styles[] = { W_auto, W_none, W_hidden, W_solid, W_dashed, W_dotted, W_double, W_groove, W_ridge, W_inset, W_outset, 0 };
#define line_styles (outline_styles + 1)  // only an outline can be "auto"
static const word overflows[] = { W_visible, W_hidden, W_scroll, W_auto, W_clip, W_overlay, 0 };
static const word breaks[] = { W_auto, W_avoid, W_avoid_column, W_avoid_page, W_column, W_page, W_left, W_right, W_recto, W_verso, W_always, 0 };
static const word contents[] = { W_normal, W_flex_start, W_flex_end, W_flow_start, W_flow_end, W_start, W_end, W_center, W_space_between, W_space_around, W_space_evenly,
                                 W_stretch, W_left, W_right, W_baseline, 0 };
static const word aligns[] = { W_auto, W_normal, W_flex_start, W_flex_end, W_flow_start, W_flow_end, W_start, W_end, W_center, W_stretch, W_baseline, W_left, W_right,
                               W_self_start, W_self_end, 0 };
static const word blend_modes[] = { W_normal, W_multiply, W_screen, W_overlay, W_darken, W_lighten, W_color_dodge, W_color_burn, W_hard_light, W_soft_light, W_difference,
                                    W_exclusion, W_hue, W_saturation, W_color, W_luminosity, W_plus_lighter, 0 };
static const struct field fields[] = {
#define WORD(name, member, ...) { name, OFFSET(member), sizeof(word), WORDS_ONLY, 0, CHOICES(__VA_ARGS__) }
#define LIST_OF(name, member, list) { name, OFFSET(member), sizeof(word), WORDS_ONLY, 0, list }
#define SIZE(name, member, can) { name, OFFSET(member), sizeof(struct length), LENGTH_, can, NULL }
#define COLOR(name, member) { name, OFFSET(member), sizeof(uint32_t), COLOR_, 0, NULL }
#define WIDTH(name, member) { name, OFFSET(member), sizeof(float), WIDTH_, 0, NULL }
#define PIXELS(name, member) { name, OFFSET(member), sizeof(float), PIXELS_, 0, NULL }
#define AMOUNT(name, member) { name, OFFSET(member), sizeof(float), NUMBER_, 0, NULL }
    WORD(W_position, position, W_static, W_relative, W_absolute, W_fixed, W_sticky),
    WORD(W_float, floats, W_none, W_left, W_right, W_inline_start, W_inline_end),
    WORD(W_clear, clear, W_none, W_left, W_right, W_both, W_inline_start, W_inline_end),
    WORD(W_box_sizing, box_sizing, W_content_box, W_border_box),
    LIST_OF(W_overflow_x, overflow_x, overflows), LIST_OF(W_overflow_y, overflow_y, overflows),
    WORD(W_text_overflow, text_overflow, W_clip, W_ellipsis), WORD(W_transform_box, turn_box, W_view_box, W_content_box, W_border_box, W_fill_box, W_stroke_box),
    WORD(W_flex_direction, flex_direction, W_row, W_row_reverse, W_column, W_column_reverse),
    WORD(W_flex_wrap, flex_wrap, W_nowrap, W_wrap, W_wrap_reverse),
    LIST_OF(W_justify_content, justify_content, contents), LIST_OF(W_align_content, align_content, contents),
    LIST_OF(W_align_items, align_items, aligns), LIST_OF(W_align_self, align_self, aligns),
    LIST_OF(W_justify_items, justify_items, aligns), LIST_OF(W_justify_self, justify_self, aligns),
    WORD(W_table_layout, table_layout, W_auto, W_fixed),
    WORD(W_object_fit, object_fit, W_fill, W_contain, W_cover, W_none, W_scale_down),
    WORD(W_break_inside, break_inside, W_auto, W_avoid, W_avoid_column, W_avoid_page),
    LIST_OF(W_break_before, break_before, breaks), LIST_OF(W_break_after, break_after, breaks),
    WORD(W_column_span, column_span, W_none, W_all), WORD(W_column_fill, column_fill, W_balance, W_auto),
    WORD(W_isolation, isolation, W_auto, W_isolate),
    WORD(W_content_visibility, content_visibility, W_visible, W_auto, W_hidden), WORD(W_container_type, container_type, W_normal, W_inline_size, W_size),
    WORD(W_transform_style, transform_style, W_flat, W_preserve_3d), WORD(W_backface_visibility, backface_visibility, W_visible, W_hidden),
    LIST_OF(W_mix_blend_mode, mix_blend_mode, blend_modes),
    WORD(W__webkit_box_orient, box_orient, W_horizontal, W_vertical, W_inline_axis, W_block_axis),
    WORD(W_unicode_bidi, unicode_bidi, W_normal, W_embed, W_isolate, W_plaintext),
    WORD(W_text_align, text_align, W_start, W_end, W_left, W_right, W_center, W_justify, W__webkit_center, W__webkit_left, W__webkit_right,
         W__webkit_match_parent, W_match_parent, W__internal_center),
    WORD(W_text_align_last, text_align_last, W_auto, W_start, W_end, W_left, W_right, W_center, W_justify),
    WORD(W_text_transform, text_transform, W_none, W_uppercase, W_lowercase, W_capitalize, W_full_width),
    WORD(W_word_break, word_break, W_normal, W_break_all, W_keep_all, W_break_word), WORD(W_line_break, line_break, W_auto, W_loose, W_normal, W_strict, W_anywhere),
    WORD(W_hyphens, hyphens, W_none, W_manual, W_auto), WORD(W_text_decoration_skip_ink, skip_ink, W_auto, W_none, W_all),
    WORD(W_overflow_wrap, overflow_wrap, W_normal, W_break_word, W_anywhere),
    WORD(W_visibility, visibility, W_visible, W_hidden, W_collapse),
    WORD(W_direction, direction, W_ltr, W_rtl),
    WORD(W_list_style_position, list_position, W_outside, W_inside),
    WORD(W_border_collapse, border_collapse, W_separate, W_collapse),
    WORD(W_caption_side, caption_side, W_top, W_bottom),
    WORD(W_empty_cells, empty_cells, W_show, W_hide),
    WORD(W_pointer_events, pointer_events, W_auto, W_none, W_all, W_visible, W_fill, W_stroke), WORD(W_user_select, user_select, W_auto, W_none, W_text, W_all),
    WORD(W_fill_rule, fill_rule, W_nonzero, W_evenodd), WORD(W_clip_rule, clip_rule, W_nonzero, W_evenodd),
    WORD(W_stroke_linecap, line_cap, W_butt, W_round, W_square), WORD(W_stroke_linejoin, line_join, W_miter, W_round, W_bevel),
    WORD(W_font_synthesis_weight, fake_weight, W_auto, W_none), WORD(W_font_synthesis_style, fake_style, W_auto, W_none),
    WORD(W_font_synthesis_small_caps, fake_caps, W_auto, W_none), WORD(W_text_anchor, text_anchor, W_start, W_middle, W_end), WORD(W_font_kerning, kerning, W_auto, W_normal, W_none),
    SIZE(W_width, width, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE), SIZE(W_height, height, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE),
    SIZE(W_min_width, min_width, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE), SIZE(W_min_height, min_height, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE),
    SIZE(W_max_width, max_width, CAN_NONE | CAN_CONTENT | NOT_NEGATIVE), SIZE(W_max_height, max_height, CAN_NONE | CAN_CONTENT | NOT_NEGATIVE),
    SIZE(W_margin_top, margin[TOP], CAN_AUTO), SIZE(W_margin_right, margin[RIGHT], CAN_AUTO),
    SIZE(W_margin_bottom, margin[BOTTOM], CAN_AUTO), SIZE(W_margin_left, margin[LEFT], CAN_AUTO),
    SIZE(W_padding_top, padding[TOP], NOT_NEGATIVE), SIZE(W_padding_right, padding[RIGHT], NOT_NEGATIVE),
    SIZE(W_padding_bottom, padding[BOTTOM], NOT_NEGATIVE), SIZE(W_padding_left, padding[LEFT], NOT_NEGATIVE),
    SIZE(W_scroll_margin_top, scroll_margin[TOP], ONLY_FIXED), SIZE(W_scroll_margin_right, scroll_margin[RIGHT], ONLY_FIXED),
    SIZE(W_scroll_margin_bottom, scroll_margin[BOTTOM], ONLY_FIXED), SIZE(W_scroll_margin_left, scroll_margin[LEFT], ONLY_FIXED),
    SIZE(W_scroll_padding_top, scroll_padding[TOP], CAN_AUTO | NOT_NEGATIVE), SIZE(W_scroll_padding_right, scroll_padding[RIGHT], CAN_AUTO | NOT_NEGATIVE),
    SIZE(W_scroll_padding_bottom, scroll_padding[BOTTOM], CAN_AUTO | NOT_NEGATIVE), SIZE(W_scroll_padding_left, scroll_padding[LEFT], CAN_AUTO | NOT_NEGATIVE),
    SIZE(W_top, inset[TOP], CAN_AUTO), SIZE(W_right, inset[RIGHT], CAN_AUTO), SIZE(W_bottom, inset[BOTTOM], CAN_AUTO), SIZE(W_left, inset[LEFT], CAN_AUTO),
    SIZE(W_row_gap, row_gap, CAN_NORMAL | NOT_NEGATIVE), SIZE(W_column_gap, column_gap, CAN_NORMAL | NOT_NEGATIVE),
    SIZE(W_column_width, column_width, CAN_AUTO | NOT_NEGATIVE), SIZE(W_flex_basis, basis, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE),
    SIZE(W_text_indent, indent, 0), SIZE(W_stroke_width, stroke_width, NOT_NEGATIVE), SIZE(W_perspective, perspective, CAN_NONE | NOT_NEGATIVE),
    SIZE(W_text_decoration_thickness, line_size, CAN_AUTO), SIZE(W_text_underline_offset, line_offset, CAN_AUTO),
    WIDTH(W_border_top_width, border[TOP]), WIDTH(W_border_right_width, border[RIGHT]), WIDTH(W_border_bottom_width, border[BOTTOM]),
    WIDTH(W_border_left_width, border[LEFT]), WIDTH(W_outline_width, outline_width), WIDTH(W_column_rule_width, column_rule_width),
    LIST_OF(W_border_top_style, border_style[TOP], line_styles), LIST_OF(W_border_right_style, border_style[RIGHT], line_styles),
    LIST_OF(W_border_bottom_style, border_style[BOTTOM], line_styles), LIST_OF(W_border_left_style, border_style[LEFT], line_styles),
    LIST_OF(W_outline_style, outline_style, outline_styles), LIST_OF(W_column_rule_style, column_rule_style, line_styles),
    COLOR(W_border_top_color, border_color[TOP]), COLOR(W_border_right_color, border_color[RIGHT]), COLOR(W_border_bottom_color, border_color[BOTTOM]),
    COLOR(W_border_left_color, border_color[LEFT]), COLOR(W_background_color, background_color), COLOR(W_outline_color, outline_color),
    COLOR(W__webkit_text_fill_color, text_fill), COLOR(W_column_rule_color, column_rule_color), COLOR(W_text_decoration_color, line_color), COLOR(W_stop_color, stop_color),
    PIXELS(W_outline_offset, outline_offset), PIXELS(W_word_spacing, word_spacing), PIXELS(W_letter_spacing, letter_spacing),
    AMOUNT(W_opacity, opacity), { W_flex_grow, OFFSET(grow), sizeof(float), NUMBER_, NOT_NEGATIVE, NULL },
    { W_flex_shrink, OFFSET(shrink), sizeof(float), NUMBER_, NOT_NEGATIVE, NULL }, AMOUNT(W_fill_opacity, fill_opacity),
    AMOUNT(W_stroke_opacity, stroke_opacity), AMOUNT(W_stop_opacity, stop_opacity), AMOUNT(W_stroke_miterlimit, miter),
    AMOUNT(W_stroke_dashoffset, dash_start), WORD(W_text_decoration_style, line_style, W_solid, W_double, W_dotted, W_dashed, W_wavy),
};
static uint8_t field_of[WORD_COUNT];  // the number of the field for a property, plus 1

// The others, for "inherit" and "initial": what they set.
static const struct { word name; uint16_t offset, size; } more_fields[] = {
#define MORE(name, member) { name, OFFSET(member), sizeof ((struct style *)0)->member }
    MORE(W_color, color), MORE(W_display, display), MORE(W_font_size, font_size), MORE(W_font_size, size_word),
    MORE(W_font_size, size_is_fixed), MORE(W_font_family, fonts), MORE(W_font_family, families),
    MORE(W_font_weight, weight), MORE(W_font_style, italic), MORE(W_font_stretch, font_width), MORE(W_line_height, line_height), MORE(W_line_height, line_factor),
    MORE(W_white_space, white_space), MORE(W_white_space, text_wrap), MORE(W_text_wrap, text_wrap), MORE(W_text_wrap, balances), MORE(W_cursor, cursor), MORE(W_list_style_type, list_type),
    MORE(W_list_style_type, list_mark), MORE(W_list_style_image, list_image), MORE(W_border_spacing, spacing), MORE(W_text_shadow, text_shadow),
    MORE(W_quotes, quotes), MORE(W_quotes, quote_count), MORE(W_fill, fill), MORE(W_stroke, stroke), MORE(W_stroke_dasharray, dashes),
    MORE(W_stroke_dasharray, dash_count), MORE(W_background_image, back.images), MORE(W_background_image, back.image_count),
    MORE(W_background_position, back.positions), MORE(W_background_position, back.position_count), MORE(W_background_size, back.sizes),
    MORE(W_background_size, back.size_count), MORE(W_background_repeat, back.repeats), MORE(W_background_repeat, back.repeat_count),
    MORE(W_background_clip, back.clips), MORE(W_background_clip, back.clip_count), MORE(W_background_origin, back.origins), MORE(W_background_origin, back.origin_count),
    MORE(W_background_attachment, back.attachments), MORE(W_background_attachment, back.attachment_count), MORE(W_background_blend_mode, back.blends), MORE(W_background_blend_mode, back.blend_count),
    MORE(W_mask_image, mask), MORE(W_marker_start, marks), MORE(W_marker_mid, marks), MORE(W_marker_end, marks),
    MORE(W_box_shadow, shadow), MORE(W_transform, turns), MORE(W_transform, turn_count), MORE(W_translate, own_translate), MORE(W_rotate, own_rotate),
    MORE(W_scale, own_scale), MORE(W_transform_origin, turn_origin), MORE(W_object_position, object_position), MORE(W_filter, filters),
    MORE(W_filter, filter_count), MORE(W_backdrop_filter, backdrops), MORE(W_backdrop_filter, backdrop_count), MORE(W_contain, contain),
    MORE(W_container_name, container_names), MORE(W_will_change, will_change), MORE(W_contain_intrinsic_width, empty_width),
    MORE(W_contain_intrinsic_height, empty_height), MORE(W_clip_path, clip_path), MORE(W_clip, has_clip), MORE(W_vertical_align, vertical), MORE(W_vertical_align, vertical_align),
    MORE(W_text_decoration_line, line), MORE(W_text_decoration_line, line_more), MORE(W_content, content), MORE(W_content, has_content),
    MORE(W_counter_reset, counter_reset), MORE(W_counter_reset, reset_count), MORE(W_counter_increment, counter_increment),
    MORE(W_counter_increment, increment_count), MORE(W_counter_set, counter_set), MORE(W_counter_set, set_count),
    MORE(W_grid_template_columns, grid_columns), MORE(W_grid_template_rows, grid_rows), MORE(W_grid_auto_columns, auto_columns),
    MORE(W_grid_auto_rows, auto_rows), MORE(W_grid_template_areas, areas), MORE(W_grid_auto_flow, auto_flow), MORE(W_grid_auto_flow, dense),
    MORE(W_grid_column_start, column[0]), MORE(W_grid_column_end, column[1]), MORE(W_grid_row_start, row[0]), MORE(W_grid_row_end, row[1]),
    MORE(W_z_index, z), MORE(W_z_index, has_z), MORE(W_order, order), MORE(W_column_count, columns), MORE(W_orphans, orphans), MORE(W_widows, widows), MORE(W_line_clamp, line_clamp),
    MORE(W_aspect_ratio, ratio), MORE(W_aspect_ratio, ratio_auto), MORE(W_appearance, appearance), MORE(W_color_scheme, dark), MORE(W_tab_size, tab_size),
    MORE(W_font_variant_caps, small_caps), MORE(W_font_variant_ligatures, joins), MORE(W_font_variant_numeric, figures),
    MORE(W_font_variation_settings, axes), MORE(W_font_variation_settings, axis_count), MORE(W_font_feature_settings, features),
    MORE(W_font_feature_settings, feature_count), MORE(W_animation_fill_mode, animation_stays),
#define TIMES(name, member) MORE(name, member##s), MORE(name, member##_count)
    TIMES(W_transition_property, change.name), TIMES(W_transition_duration, change.time), TIMES(W_transition_delay, change.delay),
    TIMES(W_animation_name, act.name), TIMES(W_animation_duration, act.time), TIMES(W_animation_delay, act.delay),
    MORE(W_animation_iteration_count, act.counts), MORE(W_animation_iteration_count, act.counts_count), MORE(W_paint_order, stroke_first),
    MORE(W_border_top_left_radius, radius[0]), MORE(W_border_top_left_radius, radius[1]), MORE(W_border_top_right_radius, radius[2]),
    MORE(W_border_top_right_radius, radius[3]), MORE(W_border_bottom_right_radius, radius[4]), MORE(W_border_bottom_right_radius, radius[5]),
    MORE(W_border_bottom_left_radius, radius[6]), MORE(W_border_bottom_left_radius, radius[7]),
};

// Properties that stand for several others.
static const struct { word name; const word *parts; } groups[] = {
    { W_margin, CHOICES(W_margin_top, W_margin_right, W_margin_bottom, W_margin_left) },
    { W_padding, CHOICES(W_padding_top, W_padding_right, W_padding_bottom, W_padding_left) },
    { W_inset, CHOICES(W_top, W_right, W_bottom, W_left) },
    { W_scroll_margin, CHOICES(W_scroll_margin_top, W_scroll_margin_right, W_scroll_margin_bottom, W_scroll_margin_left) },
    { W_scroll_margin_block, CHOICES(W_scroll_margin_top, W_scroll_margin_bottom) }, { W_scroll_margin_inline, CHOICES(W_scroll_margin_left, W_scroll_margin_right) },
    { W_scroll_padding, CHOICES(W_scroll_padding_top, W_scroll_padding_right, W_scroll_padding_bottom, W_scroll_padding_left) },
    { W_scroll_padding_block, CHOICES(W_scroll_padding_top, W_scroll_padding_bottom) }, { W_scroll_padding_inline, CHOICES(W_scroll_padding_left, W_scroll_padding_right) },
    { W_border_width, CHOICES(W_border_top_width, W_border_right_width, W_border_bottom_width, W_border_left_width) },
    { W_border_style, CHOICES(W_border_top_style, W_border_right_style, W_border_bottom_style, W_border_left_style) },
    { W_border_color, CHOICES(W_border_top_color, W_border_right_color, W_border_bottom_color, W_border_left_color) },
    { W_border_top, CHOICES(W_border_top_width, W_border_top_style, W_border_top_color) },
    { W_border_right, CHOICES(W_border_right_width, W_border_right_style, W_border_right_color) },
    { W_border_bottom, CHOICES(W_border_bottom_width, W_border_bottom_style, W_border_bottom_color) },
    { W_border_left, CHOICES(W_border_left_width, W_border_left_style, W_border_left_color) },
    { W_border, CHOICES(W_border_width, W_border_style, W_border_color) },
    { W_font_synthesis, CHOICES(W_font_synthesis_weight, W_font_synthesis_style, W_font_synthesis_small_caps) }, { W_outline, CHOICES(W_outline_width, W_outline_style, W_outline_color) },
    { W_column_rule, CHOICES(W_column_rule_width, W_column_rule_style, W_column_rule_color) },
    { W_border_radius, CHOICES(W_border_top_left_radius, W_border_top_right_radius, W_border_bottom_right_radius, W_border_bottom_left_radius) },
    { W_background, CHOICES(W_background_color, W_background_image, W_background_position, W_background_size, W_background_repeat,
                            W_background_clip, W_background_origin, W_background_attachment) },
    { W_mask, CHOICES(W_mask_image, W_mask_position, W_mask_size, W_mask_repeat, W_mask_origin, W_mask_clip, W_mask_composite, W_mask_mode) },
    { W_font_variant, CHOICES(W_font_variant_ligatures, W_font_variant_caps, W_font_variant_numeric) },
    { W_font, CHOICES(W_font_style, W_font_variant, W_font_kerning, W_font_feature_settings, W_font_variation_settings, W_font_weight, W_font_size, W_line_height, W_font_family) },
    { W_flex, CHOICES(W_flex_grow, W_flex_shrink, W_flex_basis) },
    { W_flex_flow, CHOICES(W_flex_direction, W_flex_wrap) },
    { W_gap, CHOICES(W_row_gap, W_column_gap) },
    { W_overflow, CHOICES(W_overflow_x, W_overflow_y) },
    { W_container, CHOICES(W_container_name, W_container_type) },
    { W_contain_intrinsic_size, CHOICES(W_contain_intrinsic_width, W_contain_intrinsic_height) },
    { W_list_style, CHOICES(W_list_style_type, W_list_style_position, W_list_style_image) },
    { W_text_decoration, CHOICES(W_text_decoration_line, W_text_decoration_style, W_text_decoration_color, W_text_decoration_thickness) },
    { W_place_content, CHOICES(W_align_content, W_justify_content) },
    { W_place_items, CHOICES(W_align_items, W_justify_items) },
    { W_place_self, CHOICES(W_align_self, W_justify_self) },
    { W_grid_column, CHOICES(W_grid_column_start, W_grid_column_end) },
    { W_grid_row, CHOICES(W_grid_row_start, W_grid_row_end) },
    { W_grid_area, CHOICES(W_grid_row, W_grid_column) },
    { W_grid_template, CHOICES(W_grid_template_rows, W_grid_template_columns, W_grid_template_areas) },
    { W_grid, CHOICES(W_grid_template, W_grid_auto_rows, W_grid_auto_columns, W_grid_auto_flow) },
    { W_columns, CHOICES(W_column_width, W_column_count) },
    { W_animation, CHOICES(W_animation_name, W_animation_duration, W_animation_delay, W_animation_iteration_count, W_animation_fill_mode) },
    { W_transition, CHOICES(W_transition_property, W_transition_duration, W_transition_delay) },
    { W_margin_block, CHOICES(W_margin_top, W_margin_bottom) }, { W_margin_inline, CHOICES(W_margin_left, W_margin_right) },
    { W_padding_block, CHOICES(W_padding_top, W_padding_bottom) }, { W_padding_inline, CHOICES(W_padding_left, W_padding_right) },
    { W_inset_block, CHOICES(W_top, W_bottom) }, { W_inset_inline, CHOICES(W_left, W_right) },
    { W_border_block_width, CHOICES(W_border_top_width, W_border_bottom_width) }, { W_border_inline_width, CHOICES(W_border_left_width, W_border_right_width) },
    { W_border_block_style, CHOICES(W_border_top_style, W_border_bottom_style) }, { W_border_inline_style, CHOICES(W_border_left_style, W_border_right_style) },
    { W_border_block_color, CHOICES(W_border_top_color, W_border_bottom_color) }, { W_border_inline_color, CHOICES(W_border_left_color, W_border_right_color) },
    { W_border_block, CHOICES(W_border_top, W_border_bottom) }, { W_border_inline, CHOICES(W_border_left, W_border_right) },
};

// Other names for the same thing. Text only goes from left to right here.
static const struct { word name, same; } other_names[] = {
    { W_font_width, W_font_stretch }, { W_margin_start, W_margin_left }, { W_margin_end, W_margin_right }, { W_padding_start, W_padding_left },
    { W_margin_block_start, W_margin_top }, { W_margin_block_end, W_margin_bottom }, { W_margin_inline_start, W_margin_left },
    { W_margin_inline_end, W_margin_right }, { W_padding_block_start, W_padding_top }, { W_padding_block_end, W_padding_bottom },
    { W_padding_inline_start, W_padding_left }, { W_padding_inline_end, W_padding_right }, { W_inset_block_start, W_top },
    { W_inset_block_end, W_bottom }, { W_inset_inline_start, W_left }, { W_inset_inline_end, W_right }, { W_inline_size, W_width },
    { W_block_size, W_height }, { W_min_inline_size, W_min_width }, { W_min_block_size, W_min_height }, { W_max_inline_size, W_max_width },
    { W_max_block_size, W_max_height }, { W_border_block_start, W_border_top }, { W_border_block_end, W_border_bottom },
    { W_border_inline_start, W_border_left }, { W_border_inline_end, W_border_right }, { W_border_block_start_width, W_border_top_width },
    { W_border_block_end_width, W_border_bottom_width }, { W_border_inline_start_width, W_border_left_width },
    { W_border_inline_end_width, W_border_right_width }, { W_border_block_start_style, W_border_top_style },
    { W_border_block_end_style, W_border_bottom_style }, { W_border_inline_start_style, W_border_left_style },
    { W_border_inline_end_style, W_border_right_style }, { W_border_block_start_color, W_border_top_color },
    { W_border_block_end_color, W_border_bottom_color }, { W_border_inline_start_color, W_border_left_color },
    { W_flood_color, W_stop_color }, { W_flood_opacity, W_stop_opacity },  // no part has both
    { W_border_inline_end_color, W_border_right_color }, { W_border_start_start_radius, W_border_top_left_radius },
    { W_border_start_end_radius, W_border_top_right_radius }, { W_border_end_end_radius, W_border_bottom_right_radius },
    { W_border_end_start_radius, W_border_bottom_left_radius }, { W_grid_gap, W_gap }, { W_grid_row_gap, W_row_gap },
    { W_grid_column_gap, W_column_gap }, { W_word_wrap, W_overflow_wrap }, { W_white_space_collapse, W_white_space },
    { W_scroll_margin_block_start, W_scroll_margin_top }, { W_scroll_margin_block_end, W_scroll_margin_bottom },
    { W_scroll_margin_inline_start, W_scroll_margin_left }, { W_scroll_margin_inline_end, W_scroll_margin_right },
    { W_scroll_padding_block_start, W_scroll_padding_top }, { W_scroll_padding_block_end, W_scroll_padding_bottom },
    { W_scroll_padding_inline_start, W_scroll_padding_left }, { W_scroll_padding_inline_end, W_scroll_padding_right },
    { W_contain_intrinsic_inline_size, W_contain_intrinsic_width }, { W_contain_intrinsic_block_size, W_contain_intrinsic_height },
    { W_page_break_inside, W_break_inside }, { W_page_break_before, W_break_before }, { W_page_break_after, W_break_after },
    { W_column_break_inside, W_break_inside }, { W_text_wrap_mode, W_text_wrap }, { W_text_wrap_style, W_text_wrap }, { W__webkit_text_decoration, W_text_decoration },
};
static word same_as[WORD_COUNT];
static uint8_t group_of[WORD_COUNT];

const struct field *style_field(word property) { return property < WORD_COUNT && field_of[property] ? &fields[field_of[property] - 1] : NULL; }
const word *style_parts(word property) { return property < WORD_COUNT && group_of[property] ? groups[group_of[property] - 1].parts : NULL; }

struct tokens style_variable(const struct style *s, word name) {
    const struct variable *v = find_variable(s->variables, name);
    const struct custom *c = v ? NULL : css_custom(name);
    return v && v->state == KNOWN ? v->value : c ? c->value : (struct tokens){ 0 };
}

static const uint16_t own_colors[] = { OFFSET(border_color[0]), OFFSET(border_color[1]), OFFSET(border_color[2]), OFFSET(border_color[3]), OFFSET(background_color),
    OFFSET(outline_color), OFFSET(column_rule_color), OFFSET(stop_color), OFFSET(line_color) };
#define OWN_COLORS (sizeof own_colors / sizeof *own_colors)

static int is_inherited(size_t offset) {
    return offset < OFFSET(own);
}

static int covers(word group, word property) {  // whether one is a part of the other, or the same
    if (group == property || (group == W_white_space && property == W_text_wrap))
        return 1;
    for (const word *part = group_of[group] ? groups[group_of[group] - 1].parts : NULL; part && *part; part++)
        if (covers(*part, property))
            return 1;
    return 0;
}

struct source { const struct body *body; int is_page; uint64_t order; };  // where rules are, see struct match
#define OF_HINTS (1ull << 61)    // attributes from the time before style sheets come after the browser's own rules
#define OF_ITSELF (~0ull)        // and the part's own style after all others

// "inherit", "initial", "unset" and "revert". A group sets all of its parts.
static void reset(struct making *m, word property, word how) {
    if (group_of[property]) {
        for (const word *part = groups[group_of[property] - 1].parts; *part; part++)
            reset(m, *part, how);
        return;
    }
    struct style made;           // with the browser's own rules
    const int is_back = how == W_revert || how == W_revert_layer;
    if (is_back) {
        const struct style now = *m->style;
        const uint64_t order = m->order, end = how == W_revert_layer ? order >> 51 : OF_HINTS >> 51;
        reset(m, property, W_unset);
        for (int i = 0; i < m->source_count && m->sources[i].order >> 51 < end; i++)
            for (int j = 0; j < m->sources[i].body->count; j++) {
                const struct declaration *d = &m->sources[i].body->items[j];
                m->order = m->sources[i].order;
                if ((!d->important || !m->sources[i].is_page) && covers(style_name(d->property), property))
                    use(m, d);
            }
        made = *m->style;
        *m->style = now;
        m->order = order;
    }
    const struct field *f = field_of[property] ? &fields[field_of[property] - 1] : NULL;
    for (size_t i = 0; i < (f ? 1 : sizeof more_fields / sizeof *more_fields); i++) {
        if (!f && more_fields[i].name != property)
            continue;
        const size_t offset = f ? f->offset : more_fields[i].offset, size = f ? f->size : more_fields[i].size;
        const struct style *from = is_back ? &made : how == W_inherit || (how == W_unset && is_inherited(offset)) ? m->parent : m->usual;
        takes_more |= from == m->parent && !is_inherited(offset);
        memcpy((char *)m->style + offset, (const char *)from + offset, size);
        for (size_t k = 0; from == m->parent && k < OWN_COLORS; k++)
            if (from->by_text >> k & 1 && own_colors[k] >= offset && own_colors[k] < offset + size)
                *(uint32_t *)((char *)m->style + own_colors[k]) = CURRENT;
    }
}

static int safe_bit(word property) {
    static const word all[] = { W_justify_content, W_align_content, W_justify_items, W_align_items, W_justify_self, W_align_self };
    for (int i = 0; i < 6; i++)
        if (all[i] == property)
            return 1 << i;
    return 0;
}

static int read_field(struct making *m, const struct field *f, struct tokens *t) {
    static const word widths[] = { W_thin, W_medium, W_thick, 0 };
    struct style *s = m->style;
    void *to = (char *)s + f->offset;
    word w;
    switch (f->kind) {
    case WORDS_ONLY:
        s->safe &= ~safe_bit(f->name);
        if (t->at < t->end && t->at->kind == NAME && t->at->name == W_safe)
            s->safe |= safe_bit(f->name);
        if (t->at < t->end && t->at->kind == NAME && (t->at->name == W_safe || t->at->name == W_unsafe || t->at->name == W_legacy
                                                      || t->at->name == W_first || (t->at->name == W_last && t->end - t->at > 1)) && t->at + 1 < t->end)
            t->at++;
        if (!read_word(t, f->choices, &w))
            return 0;
        *(word *)to = w == W_flow_start ? W_start : w == W_flow_end ? W_end : w;  // the same as long as text goes from left to right
        return 1;
    case LENGTH_:
        if (f->name == W_flex_basis && t->at < t->end && t->at->kind == NAME && t->at->name == W_content) {
            *(struct length *)to = (struct length){ .kind = MAX_CONTENT };
            t->at++;
            return 1;
        }
        return read_length(t, &m->context, f->can, to);
    case COLOR_:
        return read_color(t, &m->context, to);
    case WIDTH_: {
        float px;
        if (read_word(t, widths, &w)) {
            *(float *)to = w == W_thin ? 1 : w == W_medium ? 3 : 5;
            return 1;
        }
        if (!read_px(t, &m->context, &px) || px < 0)
            return 0;
        *(float *)to = px > 0 && px < 1 ? 1 : floorf(px);  // borders are whole dots
        return 1;
    }
    case PIXELS_: {
        struct length l;
        if (t->at < t->end && t->at->kind == NAME && t->at->name == W_normal) {
            t->at++;
            *(float *)to = 0;
            return 1;
        }
        if (!read_length(t, &m->context, 0, &l))
            return 0;
        *(float *)to = length_of(l, m->style->font_size);
        return 1;
    }
    default:
        if (t->at < t->end && t->at->kind == PERCENT && !f->can) {
            *(float *)to = t->at++->number / 100;
            return 1;
        }
        return read_number(t, &m->context, to) && !(f->can & NOT_NEGATIVE && *(float *)to < 0);
    }
}

float letter_size(float size) {  // that's how exact other browsers are, and they cut it twice
    size = floorf(size * 100 + 0.01f) / 100;
    return floorf(size * 100) / 100;
}

// How far letters reach above and below the line that they stand on, in whole dots. Letters like g aren't cut off below.
float font_up(const struct font *f, float size) {
    size = letter_size(size);
    const float up = roundf(f->ascent * size / f->units), down = f->descent * size / f->units;
    return up - (up >= 1 && roundf(down) < down);
}

float font_down(const struct font *f, float size) {
    size = letter_size(size);
    const float up = roundf(f->ascent * size / f->units), down = f->descent * size / f->units;
    return roundf(down) + (up >= 1 && roundf(down) < down);
}

float letters_up(const struct style *s) { return font_up(s->fonts->first, s->font_size); }
float letters_down(const struct style *s) { return font_down(s->fonts->first, s->font_size); }

float usual_line_height(const struct style *s) {
    return letters_up(s) + letters_down(s) + roundf(s->fonts->first->gap * letter_size(s->font_size) / s->fonts->first->units);
}

float line_height_of(const struct style *s) {
    if (s->line_height == NOTHING && s->line_factor != NOTHING)
        return floorf(s->line_factor * roundf(s->font_size * 64)) / 64;
    return s->line_height != NOTHING ? floorf(s->line_height * 64 + 0.5f) / 64 : usual_line_height(s);
}

// What pages can ask for by a word. Fonts have a short name for each of these.
const struct font_variant font_variants[] = {
#define JOIN(name, a, b, c, d) { W_##name, W_font_variant_ligatures, TAG(a, b, c, d), 1 }, { W_no_##name, W_font_variant_ligatures, TAG(a, b, c, d), 0 }
    JOIN(common_ligatures, 'l', 'i', 'g', 'a'), JOIN(discretionary_ligatures, 'd', 'l', 'i', 'g'), JOIN(historical_ligatures, 'h', 'l', 'i', 'g'),
    JOIN(contextual, 'c', 'a', 'l', 't'), { W_small_caps, W_font_variant_caps, 0, 0 }, { W_all_small_caps, W_font_variant_caps, 0, 0 },
    { W_lining_nums, W_font_variant_numeric, TAG('l', 'n', 'u', 'm'), 1 }, { W_oldstyle_nums, W_font_variant_numeric, TAG('o', 'n', 'u', 'm'), 1 },
    { W_proportional_nums, W_font_variant_numeric, TAG('p', 'n', 'u', 'm'), 1 }, { W_tabular_nums, W_font_variant_numeric, TAG('t', 'n', 'u', 'm'), 1 },
    { W_diagonal_fractions, W_font_variant_numeric, TAG('f', 'r', 'a', 'c'), 1 }, { W_stacked_fractions, W_font_variant_numeric, TAG('a', 'f', 'r', 'c'), 1 },
    { W_ordinal, W_font_variant_numeric, TAG('o', 'r', 'd', 'n'), 1 }, { W_slashed_zero, W_font_variant_numeric, TAG('z', 'e', 'r', 'o'), 1 }, { 0 }
};

static int read_variants(struct tokens *t, struct style *s, word property) {  // of one property, or of all of them for "font-variant"
    uint32_t joins = 0, figures = 0;
    word caps = 0;
    for (; t->at < t->end; t->at++) {
        const struct font_variant *v = font_variants;
        while (t->at->kind == NAME && v->name && (v->name != t->at->name || (property != W_font_variant && v->property != property)))
            v++;
        if (t->at->kind == NAME && v->name) {
            joins |= v->property == W_font_variant_ligatures ? 1u << (v - font_variants) : 0;
            figures |= v->property == W_font_variant_numeric ? 1u << (v - font_variants) : 0;
            caps = v->property == W_font_variant_caps ? v->name : caps;
        } else if (t->end - t->at != 1 || joins || figures || caps || t->at->kind != NAME || (t->at->name != W_normal && t->at->name != W_none)
                   || (t->at->name == W_none && property != W_font_variant && property != W_font_variant_ligatures)) {
            return 0;
        } else if (t->at->name == W_none) {
            joins = NO_JOINS;
        }
    }
    if (property == W_font_variant || property == W_font_variant_ligatures)
        s->joins = joins;
    if (property == W_font_variant || property == W_font_variant_numeric)
        s->figures = figures;
    if (property == W_font_variant || property == W_font_variant_caps)
        s->small_caps = caps;
    return 1;
}

static void set_font(struct style *s) {
    static const word usual[] = { W_serif, 0 };
    struct axis features[64];
    int count = 0;
    for (const struct font_variant *v = font_variants; v->name; v++)
        if ((s->joins | s->figures) & 1u << (v - font_variants))
            features[count++] = (struct axis){ v->feature, v->value };
    if (s->kerning == W_none)
        features[count++] = (struct axis){ TAG('k', 'e', 'r', 'n'), 0 };
    for (int i = 0; i < s->feature_count && count < 64; i++)
        features[count++] = s->features[i];
    const int no_fakes = (s->fake_weight == W_none) | (s->fake_style == W_none) << 1;
    s->fonts = fonts_of(&(struct wish){ s->families ? s->families : usual, s->font_width, s->weight, s->italic, no_fakes, s->font_size, s->axes, features, s->axis_count, count });
}

static int wants_other_fonts(const struct style *s, const struct style *around) {
    return s->families != around->families || s->weight != around->weight || s->italic != around->italic || s->font_width != around->font_width || s->axes != around->axes || !s->fonts
           || s->features != around->features || s->joins != around->joins || s->figures != around->figures || s->kerning != around->kerning
           || s->fake_weight != around->fake_weight || s->fake_style != around->fake_style
           || (fonts_go_by_size && s->font_size != around->font_size);
}

static int read_families(struct tokens *t, struct making *m) {
    word names[32];
    int count = 0;
    while (t->at < t->end) {
        const word name = css_family(css_split(t, ','), 1);
        if (!name)
            return 0;
        if (count < 31)
            names[count++] = name;
    }
    names[count] = 0;
    m->style->families = count ? style_keep(names, (count + 1) * sizeof *names) : m->style->families;
    return count > 0;
}

static int is_mono(const struct style *s) {  // the usual size of these is smaller, unless another font is asked for, too
    return s->families && s->families[0] == W_monospace && !s->families[1];
}

static const word size_words[] = { W_xx_small, W_x_small, W_small, W_medium, W_large, W_x_large, W_xx_large, W_xxx_large, 0 };
static void set_size_by_word(struct style *s) {
    static const float px[] = { 9, 10, 13, 16, 18, 24, 32, 48 }, mono[] = { 9, 10, 12, 13, 16, 20, 26, 39 };
    s->font_size = is_mono(s) ? mono[s->size_word - 1] : px[s->size_word - 1];
}

static int read_font_size(struct tokens *t, struct making *m) {
    static const word others[] = { W_smaller, W_larger, W_math, 0 };
    const struct context c = { m->parent, m->parent, m->context.plain_numbers };
    const float around = m->parent->font_size;
    struct style *s = m->style;
    const struct token *first = t->at;
    struct length l;
    word w;
    if (read_word(t, size_words, &w)) {
        for (s->size_word = 1; size_words[s->size_word - 1] != w; s->size_word++)
            ;
        s->size_is_fixed = 0;
        set_size_by_word(s);
        return 1;
    }
    if (read_word(t, others, &w))
        s->font_size = w == W_smaller ? around / 1.2f : w == W_larger ? around * 1.2f : around;
    else if (read_length(t, &c, NOT_NEGATIVE, &l))
        s->font_size = length_of(l, around);
    else
        return 0;
    const int by_font = first->kind == NAME || first->kind == PERCENT || (first->kind == SIZED && (first->name == W_em || first->name == W_ex || first->name == W_ch));
    s->size_word = 0;
    s->size_is_fixed = m->parent->size_is_fixed || !by_font;
    s->font_size = min2(s->font_size, 2000);
    return 1;
}

static int read_line_height(struct tokens *t, struct making *m) {
    struct length l;
    float number;
    struct style *s = m->style;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_normal) {
        t->at++;
        s->line_height = s->line_factor = NOTHING;
        return 1;
    }
    if (read_number(t, &m->context, &number)) {
        if (number < 0)
            return 0;
        s->line_factor = number;
        s->line_height = NOTHING;
        return 1;
    }
    const float height = s->line_height, factor = s->line_factor;
    if (m->parent->fonts)        // here, that's what the unit "lh" goes by
        s->line_height = line_height_of(m->parent), s->line_factor = NOTHING;
    if (!read_length(t, &m->context, NOT_NEGATIVE, &l)) {
        s->line_height = height, s->line_factor = factor;
        return 0;
    }
    s->line_height = length_of(l, s->font_size);
    s->line_factor = NOTHING;
    return 1;
}

static int read_weight(struct tokens *t, struct making *m) {
    static const word weights[] = { W_normal, W_bold, W_bolder, W_lighter, 0 };
    const int around = m->parent->weight;
    float number;
    word w;
    if (read_word(t, weights, &w))
        m->style->weight = w == W_normal ? 400 : w == W_bold ? 700 : w == W_bolder ? (around < 350 ? 400 : around < 550 ? 700 : 900)
                           : around < 550 ? 100 : around < 750 ? 400 : 700;
    else if (read_number(t, &m->context, &number) && number >= 1 && number <= 1000)
        m->style->weight = number;
    else
        return 0;
    return 1;
}

static int read_font_style(struct tokens *t, struct making *m) {
    static const word styles[] = { W_normal, W_italic, W_oblique, 0 };
    word w;
    float angle;
    if (!read_word(t, styles, &w))
        return 0;
    if (w == W_oblique)
        read_angle(t, &m->context, &angle);
    m->style->italic = w != W_normal;
    return 1;
}

// "font" goes twice: first for the font, and later, when it's known how big that is, for the line height.
static int keep_line_height(struct making *m, const struct style *before) {
    const float height = m->style->line_height, factor = m->style->line_factor;
    if (m->late) {
        *m->style = *before;
        m->style->line_height = height;
        m->style->line_factor = factor;
    }
    return 1;
}

static int read_axes(struct tokens *t, const struct axis **axes, int *count, int is_feature) {  // those can be on, which is 1, or off
    struct axis list[64];
    int found = 0, wants_more = 0;
    while (t->at < t->end && t->at->kind == STRING && t->at->length == 4) {
        const uint8_t *name = (const uint8_t *)t->at++->text;
        const int is_number = t->at < t->end && t->at->kind == NUMBER;
        const int is_word = is_feature && t->at < t->end && t->at->kind == NAME && (t->at->name == W_on || t->at->name == W_off);
        if (!is_number && !is_word && !is_feature)
            return 0;
        const struct axis new = { TAG(name[0], name[1], name[2], name[3]), is_number ? t->at->number : !is_word || t->at->name == W_on };
        int place = 0;           // in the order of their names, and the last one of the same name counts
        while (place < found && list[place].name < new.name)
            place++;
        if (found == 64)
            return 0;
        if (place == found || list[place].name != new.name)
            memmove(&list[place + 1], &list[place], (found++ - place) * sizeof *list);
        list[place] = new;
        t->at += is_number || is_word;
        wants_more = read_mark(t, ',');
        if (!wants_more)
            break;
    }
    if (!found && t->at < t->end && t->at->kind == NAME && t->at->name == W_normal)
        t->at++;
    *axes = found ? style_keep(list, found * sizeof *list) : NULL;
    *count = found;
    return t->at == t->end && !wants_more;
}

static int read_font(struct tokens *t, struct making *m) {
    static const word systems[] = { W_caption, W_icon, W_menu, W_message_box, W_small_caption, W_status_bar, 0 };
    static const word others[] = { W_normal, W_small_caps, 0 };
    struct style before = *m->style, *s = m->style;
    word w;
    s->weight = 400;
    s->italic = 0;
    s->font_width = 100;
    s->line_height = s->line_factor = NOTHING;
    s->axes = s->features = NULL;
    s->axis_count = s->feature_count = s->joins = s->figures = s->small_caps = 0;
    s->kerning = W_auto;
    if (read_word(t, systems, &w)) {
        static const word sans[] = { W_sans_serif, 0 };
        s->families = sans;
        s->font_size = 16;
        s->size_word = 0;
        s->size_is_fixed = 1;
        return keep_line_height(m, &before);
    }
    for (int i = 0; i < 4; i++)
        if (!read_font_style(t, m) && !read_word(t, others, &w) && !read_weight(t, m) && t->at < t->end && t->at->kind == NAME && css_font_width(t->at) != NOTHING)
            s->font_width = css_font_width(t->at++);
        else if (t->at[-1].name == W_small_caps)
            s->small_caps = W_small_caps;
    // the families decide how big "medium" is, but they come last
    struct tokens families = *t;
    while (families.at < families.end && !(families.at->kind == STRING || (families.at->kind == NAME && families.at > t->at
                                                                             && !(families.at[-1].kind == MARK && families.at[-1].name == '/'))))
        families.at++;
    struct tokens probe = families;
    const int is_fine = read_families(&probe, m) && read_font_size(t, m);
    if (m->late)
        s->font_size = before.font_size;  // letters that are all as wide are smaller, and that's known by now
    if (!is_fine || (read_mark(t, '/') && !read_line_height(t, m)) || t->at != families.at) {
        *s = before;
        return 0;
    }
    t->at = t->end;
    return keep_line_height(m, &before);
}

static int read_display(struct tokens *t, struct making *m) {
    static const word displays[] = { W_none, W_contents, W_block, W_inline, W_flow_root, W_inline_block, W_flex, W_inline_flex, W_grid, W_inline_grid,
        W_table, W_inline_table, W_table_row, W_table_cell, W_table_row_group, W_table_header_group, W_table_footer_group, W_table_column,
        W_table_column_group, W_table_caption, W_list_item, W__webkit_box, W__webkit_inline_box, W__webkit_flex, W__webkit_inline_flex, W_ruby, W_math,
        W_flow, 0 };
    word a, b = 0;
    if (!read_word(t, displays, &a) || (t->at < t->end && !read_word(t, displays, &b)))
        return 0;
    if (b) {  // like "inline flex" or "block flow"
        const word outer = a == W_block || a == W_inline ? a : b, inner = outer == a ? b : a;
        if ((outer != W_block && outer != W_inline) || (inner != W_flow && inner != W_flow_root && inner != W_flex && inner != W_grid && inner != W_table
                                                        && inner != W_ruby && inner != W_math && inner != W_list_item))
            return 0;
        a = inner == W_flow || inner == W_block || inner == W_inline ? outer : outer == W_block ? inner : inner == W_flex ? W_inline_flex
            : inner == W_grid ? W_inline_grid : inner == W_table ? W_inline_table : W_inline_block;
    }
    m->style->display = a == W__webkit_flex ? W_flex : a == W__webkit_inline_flex ? W_inline_flex : a == W_flow ? W_block : a == W_math ? W_inline : a;
    return 1;
}

static int read_shadows(struct tokens *t, struct making *m, const struct shadow **result) {
    struct shadow all[32] = { 0 };
    int found = 0;
    *result = NULL;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        return 1;
    }
    while (t->at < t->end) {
        struct tokens one = css_split(t, ',');
        struct shadow *s = &all[found < 32 ? found++ : 31];
        float *sizes[] = { &s->x, &s->y, &s->blur, &s->spread };
        int count = 0, has_color = 0;
        *s = (struct shadow){ .color = CURRENT };
        while (one.at < one.end) {
            if (one.at->kind == NAME && one.at->name == W_inset) {
                s->inside = 1;
                one.at++;
            } else if (count < 4 && read_px(&one, &m->context, sizes[count])) {
                count++;
            } else if (!has_color && read_color(&one, &m->context, &s->color)) {
                has_color = 1;
            } else {
                return 0;
            }
        }
        if (count < 2 || s->blur < 0)
            return 0;
    }
    for (int i = found; i--;) {
        all[i].next = *result;
        *result = style_keep(&all[i], sizeof *all);
    }
    return found > 0;
}

static const struct shadow *with_colors(const struct shadow *shadow, const struct style *s) {
    if (!shadow)
        return NULL;
    struct shadow new = *shadow;
    new.color = real_color(new.color, s);
    new.next = with_colors(new.next, s);
    return style_keep(&new, sizeof new);
}

static int read_turns(struct tokens *t, struct making *m, const struct turn **result, int *result_count) {
    struct turn turns[32];
    int count = 0;
    const struct context *c = &m->context;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        *result_count = 0;
        return 1;
    }
    while (t->at < t->end && count < 32) {
        const struct token *f = t->at;
        if (f->kind != FUNCTION)
            return 0;
        struct tokens in = { f + 1, f + 1 + f->length < t->end ? f + 1 + f->length : t->end };
        t->at = in.end < t->end ? in.end + 1 : t->end;
        struct turn turn = { .kind = f->name, .a = 1, .b = 1 };
        float numbers[16] = { 0 };
        int got = 0;
        switch (f->name) {
        case W_translate: case W_translatex: case W_translatey: case W_translate3d: case W_translatez:
            turn.kind = W_translate;
            if (!read_length(&in, c, 0, f->name == W_translatey ? &turn.y : &turn.x))
                return 0;
            if (f->name == W_translatez)
                turn.x = (struct length){ 0 };
            if ((f->name == W_translate || f->name == W_translate3d) && (read_mark(&in, ',') || (c->plain_numbers && in.at < in.end))
                && !read_length(&in, c, 0, &turn.y))
                return 0;
            break;
        case W_scale: case W_scalex: case W_scaley: case W_scale3d: case W_scalez:
            turn.kind = W_scale;
            for (float *n = &turn.a; in.at < in.end && got < 3; got++) {
                if (in.at->kind == PERCENT)
                    numbers[got] = in.at++->number / 100;
                else if (!read_number(&in, c, &numbers[got]))
                    return 0;
                read_mark(&in, ',');
                (void)n;
            }
            if (f->name == W_scaley)
                turn.b = numbers[0];
            else if (f->name != W_scalez)
                turn.a = numbers[0], turn.b = f->name == W_scalex ? 1 : got > 1 ? numbers[1] : numbers[0];
            break;
        case W_rotate: case W_rotatez: case W_rotate3d: case W_rotatex: case W_rotatey:
            turn.kind = W_rotate;
            while (f->name == W_rotate3d && got < 3 && read_number(&in, c, &numbers[got++]))
                read_mark(&in, ',');
            if (!read_angle(&in, c, &turn.a))
                return 0;
            if (f->name == W_rotatex || f->name == W_rotatey || f->name == W_rotate3d) {  // how that looks from the front
                const float n = sinf(turn.a), o = cosf(turn.a), long_ = sqrtf(numbers[0] * numbers[0] + numbers[1] * numbers[1] + numbers[2] * numbers[2]);
                const float x = f->name == W_rotatex ? 1 : long_ > 0 ? numbers[0] / long_ : 0, y = f->name == W_rotatey ? 1 : long_ > 0 ? numbers[1] / long_ : 0;
                const float z = long_ > 0 ? numbers[2] / long_ : 0;
                turn = (struct turn){ .kind = W_matrix, .a = o + x * x * (1 - o), .b = x * y * (1 - o) + z * n, .c = x * y * (1 - o) - z * n, .d = o + y * y * (1 - o),
                                      .is_back = o + z * z * (1 - o) < 0 };
            }
            if (f->name == W_rotate && in.at < in.end && c->plain_numbers) {  // SVG can also say around which point
                float x, y;
                read_mark(&in, ',');
                if (!read_px(&in, c, &x) || (read_mark(&in, ','), !read_px(&in, c, &y)) || count + 3 > 32)
                    return 0;
                turns[count++] = (struct turn){ .kind = W_translate, .x.px = x, .y.px = y };
                turns[count++] = turn;
                turn = (struct turn){ .kind = W_translate, .x.px = -x, .y.px = -y };
            }
            break;
        case W_skew: case W_skewx: case W_skewy:
            turn.kind = W_skew;
            turn.a = turn.b = 0;
            if (!read_angle(&in, c, f->name == W_skewy ? &turn.b : &turn.a))
                return 0;
            if (f->name == W_skew && read_mark(&in, ','))
                read_angle(&in, c, &turn.b);
            break;
        case W_matrix: case W_matrix3d:
            turn.kind = W_matrix;
            while (got < 16 && read_number(&in, c, &numbers[got])) {
                got++;
                read_mark(&in, ',');
            }
            if (got != (f->name == W_matrix ? 6 : 16))
                return 0;
            turn.a = numbers[0], turn.b = numbers[1];
            turn.c = numbers[got == 6 ? 2 : 4], turn.d = numbers[got == 6 ? 3 : 5];
            turn.x.px = numbers[got == 6 ? 4 : 12], turn.y.px = numbers[got == 6 ? 5 : 13], turn.is_back = got == 16 && numbers[10] < 0;
            break;
        case W_perspective:
            continue;
        default:
            return 0;
        }
        if (count < 32)
            turns[count++] = turn;
        read_mark(t, ',');
    }
    *result = style_keep(turns, count * sizeof *turns);
    *result_count = count;
    return 1;
}

static int read_filters(struct tokens *t, struct making *m, const struct filter **result, int *result_count) {
    struct filter filters[8];
    int count = 0;
    *result = NULL;
    *result_count = 0;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        return 1;
    }
    while (t->at < t->end && count < 8) {
        const struct token *f = t->at;
        const struct token *link = cut_link(*t);
        if (link) {
            t->at = f->kind == FUNCTION ? f + f->length + 2 : f + 1;
            filters[count++] = (struct filter){ .kind = W_url, .address = link->text, .length = link->length };
            continue;
        }
        static const word known[] = { W_blur, W_brightness, W_contrast, W_drop_shadow, W_grayscale, W_hue_rotate, W_invert, W_opacity, W_saturate, W_sepia, 0 };
        const word *k = known;
        while (*k && *k != f->name)
            k++;
        if (f->kind != FUNCTION || !*k)
            return 0;
        struct tokens in = { f + 1, f + 1 + f->length < t->end ? f + 1 + f->length : t->end };
        t->at = in.end < t->end ? in.end + 1 : t->end;
        struct filter *filter = &filters[count++];
        *filter = (struct filter){ .kind = f->name, .amount = f->name == W_blur ? 0 : 1 };
        if (f->name == W_drop_shadow) {
            if (!read_shadows(&in, m, &filter->shadow))
                return 0;
            filter->shadow = with_colors(filter->shadow, m->style);
        } else if (in.at < in.end && in.at->kind == PERCENT) {
            filter->amount = in.at->number / 100;
        } else if (in.at < in.end && !(f->name == W_blur ? read_px(&in, &m->context, &filter->amount)
                                       : f->name == W_hue_rotate ? read_angle(&in, &m->context, &filter->amount)
                                                                 : read_number(&in, &m->context, &filter->amount))) {
            return 0;
        }
    }
    *result = style_keep(filters, count * sizeof *filters);
    *result_count = count;
    return 1;
}

// Backgrounds can have several pictures. Each of these lists has something for each one.
#define MOST_LAYERS 16
static const word boxes[] = { W_border_box, W_padding_box, W_content_box, W_text, 0 };
static const word attachments[] = { W_scroll, W_fixed, W_local, 0 };
static const word repeat_words[] = { W_repeat, W_no_repeat, W_space, W_round, 0 };

static int read_repeats(struct tokens *t, struct repeats *r) {
    static const word both[] = { W_repeat_x, W_repeat_y, 0 };
    word w;
    if (read_word(t, both, &w)) {
        *r = w == W_repeat_x ? (struct repeats){ W_repeat, W_no_repeat } : (struct repeats){ W_no_repeat, W_repeat };
        return 1;
    }
    if (!read_word(t, repeat_words, &r->x))
        return 0;
    r->y = r->x;
    read_word(t, repeat_words, &r->y);
    return 1;
}

static int read_picture_size(struct tokens *t, struct making *m, struct picture_size *size) {
    static const word fits[] = { W_cover, W_contain, 0 };
    *size = (struct picture_size){ .wide.kind = AUTO, .high.kind = AUTO };
    if (read_word(t, fits, &size->fit))
        return 1;
    if (!read_length(t, &m->context, CAN_AUTO | NOT_NEGATIVE, &size->wide))
        return 0;
    read_length(t, &m->context, CAN_AUTO | NOT_NEGATIVE, &size->high);
    return 1;
}

static const word mask_modes[] = { W_match_source, W_alpha, W_luminance, 0 };
static const word mask_boxes[] = { W_border_box, W_padding_box, W_content_box, W_fill_box, W_stroke_box, W_view_box, W_no_clip, 0 };
static const word joints[] = { W_add, W_subtract, W_intersect, W_exclude, W_source_over, W_source_out, W_source_in, W_xor, 0 };  // the last four are old names

static int read_layers(struct tokens *t, struct making *m, word property) {
    struct style *s = m->style;
    struct layers mask = s->mask ? *s->mask : (struct layers){ 0 }, *to = &mask;
    struct image images[MOST_LAYERS];
    struct position positions[MOST_LAYERS];
    struct picture_size sizes[MOST_LAYERS];
    struct repeats repeats[MOST_LAYERS];
    word words[MOST_LAYERS];
    int count = 0;
    for (; t->at < t->end && count < MOST_LAYERS; count++) {
        struct tokens one = css_split(t, ',');
        int good = 0;
        switch (property) {
        case W_background_image: case W_mask_image:
            good = read_image(&one, &m->context, &images[count]);
            break;
        case W_background_position: case W_mask_position:
            good = read_position(&one, &m->context, &positions[count]);
            break;
        case W_background_size: case W_mask_size:
            good = read_picture_size(&one, m, &sizes[count]);
            break;
        case W_background_repeat: case W_mask_repeat:
            good = read_repeats(&one, &repeats[count]);
            break;
        case W_background_attachment:
            good = read_word(&one, attachments, &words[count]);
            break;
        case W_background_blend_mode:
            good = read_word(&one, blend_modes, &words[count]);
            break;
        case W_mask_mode:
            good = read_word(&one, mask_modes, &words[count]);
            break;
        case W_mask_composite:
            good = read_word(&one, joints, &words[count]);
            for (int i = 4; joints[i]; i++)
                words[count] = words[count] == joints[i] ? joints[i - 4] : words[count];
            break;
        case W_mask_clip: case W_mask_origin:
            good = read_word(&one, mask_boxes, &words[count]);
            break;
        default:
            good = read_word(&one, boxes, &words[count]);
        }
        if (!good || one.at < one.end)
            return 0;
    }
    if (!count)
        return 0;
    switch (property) {
#define KEEP(name, for_mask, list, member, number) \
        case name: to = &s->back; /* fall through */ case for_mask: to->member = style_keep(list, count * sizeof *list); to->number = count; break
        KEEP(W_background_image, W_mask_image, images, images, image_count);
        KEEP(W_background_position, W_mask_position, positions, positions, position_count);
        KEEP(W_background_size, W_mask_size, sizes, sizes, size_count);
        KEEP(W_background_repeat, W_mask_repeat, repeats, repeats, repeat_count);
        KEEP(W_background_attachment, W_mask_mode, words, attachments, attachment_count);
        KEEP(W_background_blend_mode, W_mask_composite, words, blends, blend_count);
        KEEP(W_background_clip, W_mask_clip, words, clips, clip_count);
        KEEP(W_background_origin, W_mask_origin, words, origins, origin_count);
    }
    if (to == &mask)
        s->mask = style_keep(&mask, sizeof mask);
    return 1;
}

static int read_background(struct tokens *t, struct making *m, int is_mask) {
    struct image images[MOST_LAYERS] = { 0 };
    struct position positions[MOST_LAYERS];
    struct picture_size sizes[MOST_LAYERS];
    struct repeats repeats[MOST_LAYERS];
    word clips[MOST_LAYERS], origins[MOST_LAYERS], fixed[MOST_LAYERS], how[MOST_LAYERS];
    uint32_t color = 0;
    int count = 0;
    struct style *s = m->style;
    for (; t->at < t->end && count < MOST_LAYERS; count++) {
        struct tokens one = css_split(t, ',');
        const int last = t->at >= t->end;
        int has_image = 0, has_position = 0, has_repeat = 0, has_color = 0, has_box = 0;
        word w;
        positions[count] = (struct position){ 0 };
        sizes[count] = (struct picture_size){ .wide.kind = AUTO, .high.kind = AUTO };
        repeats[count] = (struct repeats){ W_repeat, W_repeat };
        clips[count] = W_border_box;
        origins[count] = is_mask ? W_border_box : W_padding_box;
        fixed[count] = is_mask ? W_match_source : W_scroll;
        how[count] = W_add;
        if (one.at >= one.end)
            return 0;
        while (one.at < one.end) {
            if (!has_image && read_image(&one, &m->context, &images[count])) {
                has_image = 1;
            } else if (!has_position && read_position(&one, &m->context, &positions[count])) {
                has_position = 1;
                if (read_mark(&one, '/') && !read_picture_size(&one, m, &sizes[count]))
                    return 0;
            } else if (!has_repeat && read_repeats(&one, &repeats[count])) {
                has_repeat = 1;
            } else if (read_word(&one, is_mask ? mask_modes : attachments, &fixed[count]) || (is_mask && read_word(&one, joints, &how[count]))) {
                continue;
            } else if (read_word(&one, is_mask ? mask_boxes : boxes, &w)) {
                clips[count] = w;
                if (w != W_no_clip && !has_box++)
                    origins[count] = w == W_text ? W_padding_box : w;
            } else if (!is_mask && last && !has_color && read_color(&one, &m->context, &color)) {
                has_color = 1;
            } else {
                return 0;
            }
        }
    }
    if (!count)
        return 0;
    struct layers layers = { style_keep(images, count * sizeof *images), style_keep(positions, count * sizeof *positions), style_keep(sizes, count * sizeof *sizes),
        style_keep(repeats, count * sizeof *repeats), style_keep(clips, count * sizeof *clips), style_keep(origins, count * sizeof *origins),
        style_keep(fixed, count * sizeof *fixed), is_mask ? style_keep(how, count * sizeof *how) : s->back.blends, count, count, count, count, count, count, count,
        is_mask ? count : s->back.blend_count };
    if (count == 1 && !images->kind)
        layers.image_count = 0;
    if (is_mask)
        return s->mask = style_keep(&layers, sizeof layers), 1;
    s->background_color = color;
    s->back = layers;
    return 1;
}

static int read_position_side(struct tokens *t, struct making *m, int vertical) {
    struct position positions[MOST_LAYERS];
    struct style *s = m->style;
    int count = 0;
    for (; t->at < t->end && count < MOST_LAYERS; count++) {
        struct tokens one = css_split(t, ',');
        struct position p;
        if (!read_position(&one, &m->context, &p))
            return 0;
        positions[count] = s->back.position_count ? s->back.positions[count % s->back.position_count] : (struct position){ 0 };
        if (vertical)
            positions[count].y = p.y.part == 0.5f && !p.y.px ? p.x : p.y;
        else
            positions[count].x = p.x;
    }
    s->back.positions = style_keep(positions, count * sizeof *positions);
    s->back.position_count = count;
    return count > 0;
}

// Grids
static int read_track(struct tokens *t, struct making *m, struct track *track) {
    *track = (struct track){ 0 };
    if (t->at < t->end && t->at->kind == SIZED && t->at->name == W_fr) {
        track->share = max2(t->at++->number, 0);
        track->least.kind = AUTO;
        track->most.kind = AUTO;
        return 1;
    }
    if (t->at < t->end && t->at->kind == FUNCTION && t->at->name == W_minmax) {
        const struct token *f = t->at;
        struct tokens in = { f + 1, f + 1 + f->length < t->end ? f + 1 + f->length : t->end };
        t->at = in.end < t->end ? in.end + 1 : t->end;
        if (!read_length(&in, &m->context, CAN_AUTO | CAN_CONTENT, &track->least) || !read_mark(&in, ','))
            return 0;
        if (in.at < in.end && in.at->kind == SIZED && in.at->name == W_fr) {
            track->share = in.at->number;
            track->most.kind = AUTO;
            return 1;
        }
        return read_length(&in, &m->context, CAN_AUTO | CAN_CONTENT, &track->most);
    }
    if (!read_length(t, &m->context, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE, &track->most))
        return 0;
    track->least = track->most;
    if (track->most.kind == FIT_CONTENT)
        track->least = (struct length){ .kind = AUTO };
    return 1;
}

struct track_reader { LIST(struct track) items; LIST(struct line_name) names; };
static void read_line_names(struct tokens *t, struct track_reader *r) {
    while (t->at < t->end && t->at->kind == OPEN_ && t->at->name == '[') {
        const struct token *stop = t->at + 1 + t->at->length;
        for (t->at++; t->at < stop && t->at < t->end; t->at++)
            if (t->at->kind == NAME)
                ADD(&r->names) = (struct line_name){ t->at->name, r->items.count };
        t->at = stop < t->end ? stop + 1 : t->end;
    }
}

static int read_tracks(struct tokens *t, struct making *m, const struct tracks **result) {
    struct track_reader r = { 0 };
    struct tracks tracks = { 0 };
    int good = 1;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        *result = NULL;
        return 1;
    }
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_subgrid) {
        t->at = t->end;
        tracks.subgrid = 1;
        *result = style_keep(&tracks, sizeof tracks);
        return 1;
    }
    while (good && t->at < t->end) {
        read_line_names(t, &r);
        if (t->at >= t->end)
            break;
        if (t->at->kind == FUNCTION && t->at->name == W_repeat) {
            const struct token *f = t->at;
            struct tokens in = { f + 1, f + 1 + f->length < t->end ? f + 1 + f->length : t->end };
            struct tokens times = css_split(&in, ',');
            float number = 1;
            t->at = in.end < t->end ? in.end + 1 : t->end;
            const int fill = times.at < times.end && times.at->kind == NAME && (times.at->name == W_auto_fill || times.at->name == W_auto_fit);
            if (!fill)
                good = read_number(&times, &m->context, &number) && number >= 1;
            const size_t start = r.items.count;
            for (int i = 0; good && i < number && r.items.count < 1000; i++) {
                struct tokens again = in;
                while (good && again.at < again.end) {
                    struct track track;
                    read_line_names(&again, &r);
                    if (again.at >= again.end)
                        break;
                    good = read_track(&again, m, &track);
                    if (good)
                        ADD(&r.items) = track;
                }
            }
            if (fill && good) {
                tracks.again_from = start;
                tracks.again_count = r.items.count - start;
                tracks.again_fit = times.at->name == W_auto_fit;
            }
            continue;
        }
        struct track track;
        good = read_track(t, m, &track);
        if (good)
            ADD(&r.items) = track;
    }
    if (good) {
        tracks.count = r.items.count;
        tracks.name_count = r.names.count;
        tracks.items = r.items.count ? style_keep(r.items.items, r.items.count * sizeof *tracks.items) : NULL;
        tracks.names = r.names.count ? style_keep(r.names.items, r.names.count * sizeof *tracks.names) : NULL;
        *result = style_keep(&tracks, sizeof tracks);
    }
    free(r.items.items);
    free(r.names.items);
    return good && tracks.count;
}

static int read_areas(struct tokens *t, struct making *m) {
    LIST(word) names = { 0 };
    int columns = 0, rows = 0, good = 1;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        m->style->areas = NULL;
        return 1;
    }
    for (; good && t->at < t->end && t->at->kind == STRING; t->at++, rows++) {
        int count = 0;
        const char *text = t->at->text;
        for (uint32_t i = 0; i < t->at->length;) {
            const uint32_t start = i;
            while (i < t->at->length && !is_blank(text[i]) && (text[i] == '.') == (text[start] == '.'))
                i++;
            if (i > start) {     // a dot is an empty field
                ADD(&names) = text[start] == '.' ? 0 : word_small(text + start, i - start);
                count++;
            } else {
                i++;
            }
        }
        good = count && (!rows || count == columns);
        columns = count;
    }
    if (good && rows) {
        const struct areas areas = { style_keep(names.items, names.count * sizeof *names.items), columns, rows };
        m->style->areas = style_keep(&areas, sizeof areas);
    }
    free(names.items);
    return good && rows;
}

static int read_grid_template(struct tokens *t, struct making *m) {
    struct style *s = m->style;
    const struct tracks *rows = NULL, *columns = NULL;
    int has_strings = 0;
    for (const struct token *a = t->at; a < t->end; a++)
        has_strings |= a->kind == STRING;
    if (!has_strings) {
        struct tokens first = css_split(t, '/');
        if (!read_tracks(&first, m, &rows) || first.at < first.end || (t->at < t->end && !read_tracks(t, m, &columns)))
            return 0;
        s->grid_rows = rows;
        s->grid_columns = columns;
        s->areas = NULL;
        return 1;
    }
    // each string is a row, and can have its height behind it
    struct tokens first = css_split(t, '/');
    token_list strings = { 0 };
    struct track_reader r = { 0 };
    int good = 1;
    while (good && first.at < first.end) {
        read_line_names(&first, &r);
        if (first.at >= first.end)
            break;
        good = first.at->kind == STRING;
        if (good)
            ADD(&strings) = *first.at++;
        struct track track = { .least.kind = AUTO, .most.kind = AUTO };
        if (first.at < first.end && first.at->kind != STRING && !(first.at->kind == OPEN_ && first.at->name == '['))
            good = read_track(&first, m, &track);
        ADD(&r.items) = track;
    }
    struct tokens names = keep_tokens(&strings);
    good = good && read_areas(&names, m) && (t->at >= t->end || read_tracks(t, m, &columns));
    if (good) {
        const struct tracks tracks = { .items = style_keep(r.items.items, r.items.count * sizeof *tracks.items), .count = r.items.count,
                                       .names = r.names.count ? style_keep(r.names.items, r.names.count * sizeof *tracks.names) : NULL,
                                       .name_count = r.names.count };
        s->grid_rows = style_keep(&tracks, sizeof tracks);
        s->grid_columns = columns;
    }
    free(r.items.items);
    free(r.names.items);
    return good;
}

static int read_grid_line(struct tokens *t, struct making *m, struct grid_line *line) {
    float number;
    int any = 0;
    *line = (struct grid_line){ 0 };
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_auto) {
        t->at++;
        return 1;
    }
    while (t->at < t->end) {
        if (t->at->kind == NAME && t->at->name == W_span) {
            line->span = line->span ? line->span : 1;
            t->at++;
        } else if (read_number(t, &m->context, &number)) {
            if (line->span)
                line->span = max2(number, 1);
            else
                line->number = number;
        } else if (t->at->kind == NAME) {
            line->name = t->at++->name;
        } else {
            break;
        }
        any = 1;
    }
    if (line->span && line->number)
        line->span = line->number, line->number = 0;
    return any;
}

static int read_grid_lines(struct tokens *t, struct making *m, word property) {
    struct grid_line lines[4] = { 0 };
    const int most = property == W_grid_area ? 4 : 2;
    int count = 0;
    while (t->at < t->end && count < most) {
        struct tokens one = css_split(t, '/');
        if (!read_grid_line(&one, m, &lines[count++]) || one.at < one.end)
            return 0;
    }
    if (!count || t->at < t->end)
        return 0;
    // a name that's left out is the same one as on the other side
    if (property == W_grid_area) {
        const int alone = lines[0].name && !lines[0].number && !lines[0].span;
        if (count < 2 && alone)
            lines[1] = lines[0];
        if (count < 3 && alone)
            lines[2] = lines[0];
        if (count < 4 && lines[1].name && !lines[1].number && !lines[1].span)
            lines[3] = lines[1];
        m->style->row[0] = lines[0], m->style->column[0] = lines[1];
        m->style->row[1] = lines[2], m->style->column[1] = lines[3];
        return 1;
    }
    if (count < 2 && lines[0].name && !lines[0].number && !lines[0].span)
        lines[1] = lines[0];
    memcpy(property == W_grid_row ? m->style->row : m->style->column, lines, 2 * sizeof *lines);
    return 1;
}

static int read_auto_flow(struct tokens *t, struct making *m) {
    static const word flows[] = { W_row, W_column, W_dense, 0 };
    word w;
    int any = 0;
    m->style->auto_flow = W_row;
    m->style->dense = 0;
    while (read_word(t, flows, &w)) {
        if (w == W_dense)
            m->style->dense = 1;
        else
            m->style->auto_flow = w;
        any = 1;
    }
    return any;
}

static int read_grid(struct tokens *t, struct making *m) {
    struct tokens first = *t, rest = *t;
    first = css_split(&rest, '/');
    struct style *s = m->style;
    for (int side = 0; side < 2; side++) {
        struct tokens part = side ? rest : first, other = side ? first : rest;
        if (part.at >= part.end || part.at->kind != NAME || part.at->name != W_auto_flow)
            continue;
        part.at++;
        s->auto_flow = side ? W_column : W_row;
        s->dense = part.at < part.end && part.at->kind == NAME && part.at->name == W_dense;
        part.at += s->dense;
        t->at = t->end;
        return (part.at >= part.end || read_tracks(&part, m, side ? &s->auto_columns : &s->auto_rows))
               && read_tracks(&other, m, side ? &s->grid_rows : &s->grid_columns);
    }
    return read_grid_template(t, m);
}

static int read_flex(struct tokens *t, struct making *m) {
    float grow = 1, shrink = 1, number;
    struct length basis = { .part = NO_PART };
    int numbers = 0, has_basis = 0;
    if (t->at < t->end && t->at->kind == NAME && (t->at->name == W_none || t->at->name == W_auto) && t->at + 1 == t->end) {
        grow = shrink = t->at->name == W_auto;
        basis = (struct length){ .kind = AUTO };
        t->at++;
    } else {
        while (t->at < t->end) {
            if (numbers < 2 && read_number(t, &m->context, &number)) {
                if (number < 0)
                    return 0;
                *(numbers++ ? &shrink : &grow) = number;
            } else if (!has_basis && read_length(t, &m->context, CAN_AUTO | CAN_CONTENT | NOT_NEGATIVE, &basis)) {
                has_basis = 1;
            } else if (!has_basis && t->at->kind == NAME && t->at->name == W_content) {
                basis = (struct length){ .kind = MAX_CONTENT };
                has_basis = 1;
                t->at++;
            } else {
                return 0;
            }
        }
        if (!numbers && !has_basis)
            return 0;
    }
    m->style->grow = grow;
    m->style->shrink = shrink;
    m->style->basis = basis;
    return 1;
}

static int read_whole(struct tokens *t, const struct context *c, float *number) {
    if (t->at < t->end && t->at->kind == NUMBER && t->at->name == NOT_WHOLE)
        return 0;
    if (!read_number(t, c, number))
        return 0;
    *number = min2(max2(floorf(*number + 0.5f), -2147483520.0f), 2147483520.0f);  // so that it still fits in an int
    return 1;
}

static int read_counts(struct tokens *t, struct making *m, int usual, const struct counts **result, int *result_count) {
    struct counts counts[64];
    int count = 0;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        *result_count = 0;
        return 1;
    }
    while (t->at < t->end && t->at->kind == NAME) {
        const word name = word_of(t->at->text, t->at->length);
        float number = usual;
        t->at++;
        read_whole(t, &m->context, &number);
        if (count < 64)
            counts[count++] = (struct counts){ name, number };
    }
    *result = style_keep(counts, count * sizeof *counts);
    *result_count = count;
    return count > 0;
}

static int read_ink(struct tokens *t, struct making *m, struct ink *ink) {
    if (t->at >= t->end)
        return 0;
    if (t->at->kind == NAME && (t->at->name == W_none || t->at->name == W_context_fill || t->at->name == W_context_stroke)) {
        *ink = (struct ink){ 0 };
        t->at++;
        return 1;
    }
    if (t->at->kind == ADDRESS || (t->at->kind == FUNCTION && t->at->name == W_url)) {
        const struct token *a = t->at + (t->at->kind == FUNCTION);
        *ink = (struct ink){ .kind = INK_FROM, .address = a->text, .length = a->length };
        t->at = t->end;
        return 1;
    }
    if (!read_color(t, &m->context, &ink->color))
        return 0;
    ink->kind = ink->color == CURRENT ? INK_CURRENT : INK;
    return 1;
}

static int read_lines(struct tokens *t, struct style *s) {  // text-decoration-line
    static const word lines[] = { W_none, W_underline, W_overline, W_line_through, W_blink, 0 };
    word w, first = 0;
    int bits = 0;
    while (read_word(t, lines, &w)) {
        first = first ? first : w;
        bits |= w == W_underline ? 1 : w == W_overline ? 2 : w == W_line_through ? 4 : 0;
    }
    if (!first)
        return 0;
    s->line = first == W_blink ? W_none : first;
    s->line_more = bits;
    return 1;
}

static int read_decoration(struct tokens *t, struct making *m) {
    static const word styles[] = { W_solid, W_double, W_dotted, W_dashed, W_wavy, 0 };
    static const word from_font[] = { W_from_font, 0 };
    struct style *s = m->style;
    int any = 0;
    word w;
    s->line = W_none;
    s->line_more = 0;
    s->line_style = W_solid;
    s->line_color = CURRENT;
    s->line_size.kind = AUTO;
    while (t->at < t->end) {
        if (!read_lines(t, s) && !read_word(t, styles, &s->line_style) && !read_color(t, &m->context, &s->line_color)
            && !read_length(t, &m->context, CAN_AUTO, &s->line_size) && !read_word(t, from_font, &w))
            return 0;
        any = 1;
    }
    return any;
}

static int read_list_type(struct tokens *t, struct style *s) {
    static const word types[] = { W_none, W_disc, W_circle, W_square, W_decimal, W_decimal_leading_zero, W_lower_alpha, W_upper_alpha, W_lower_latin,
        W_upper_latin, W_lower_roman, W_upper_roman, W_lower_greek, W_disclosure_open, W_disclosure_closed, W_armenian, W_georgian, 0 };
    if (t->at < t->end && t->at->kind == STRING) {
        s->list_type = W_text;
        s->list_mark = t->at->text;
        s->list_mark_length = t->at++->length;
        return 1;
    }
    if (read_word(t, types, &s->list_type))
        return 1;
    if (t->at < t->end && t->at->kind == NAME && t->at->name >= WORD_COUNT) {  // one from @counter-style, or a language's own digits
        s->list_type = W_decimal;
        t->at++;
        return 1;
    }
    return 0;
}

static int read_list_style(struct tokens *t, struct making *m) {
    static const word places[] = { W_inside, W_outside, 0 };
    struct style *s = m->style;
    int any = 0, none = 0;
    s->list_type = W_disc;
    s->list_position = W_outside;
    s->list_image = (struct image){ 0 };
    while (t->at < t->end) {
        if (t->at->kind == NAME && t->at->name == W_none)
            none = 1;
        if (!read_word(t, places, &s->list_position) && !read_list_type(t, s) && !read_image(t, &m->context, &s->list_image))
            return 0;
        any = 1;
    }
    if (none && s->list_type == W_disc)
        s->list_type = W_none;
    return any;
}

static int read_vertical(struct tokens *t, struct making *m) {
    static const word aligns[] = { W_baseline, W_top, W_middle, W_bottom, W_text_top, W_text_bottom, W_sub, W_super, 0 };
    struct style *s = m->style;
    struct length l;
    if (read_word(t, aligns, &s->vertical_align))
        return 1;
    if (!read_length(t, &m->context, 0, &l))
        return 0;
    s->vertical = l;
    s->vertical_align = W_length;
    return 1;
}

static int read_white_space(struct tokens *t, struct style *s) {
    static const word all[] = { W_normal, W_nowrap, W_pre, W_pre_wrap, W_pre_line, W_break_spaces, W_collapse, W_preserve, W_preserve_breaks, W_wrap, 0 };
    word w;
    int any = 0;
    while (read_word(t, all, &w)) {
        any = 1;
        if (w == W_wrap || w == W_nowrap)
            s->text_wrap = w;
        if (w == W_normal || w == W_nowrap || w == W_collapse)
            s->white_space = W_collapse;
        if (w == W_normal || w == W_pre_wrap || w == W_pre_line || w == W_break_spaces)
            s->text_wrap = W_wrap;
        if (w == W_pre)
            s->text_wrap = W_nowrap;
        if (w == W_pre || w == W_pre_wrap || w == W_preserve)
            s->white_space = W_preserve;
        if (w == W_pre_line || w == W_preserve_breaks)
            s->white_space = W_preserve_breaks;
        if (w == W_break_spaces)
            s->white_space = W_break_spaces;
    }
    return any;
}

const struct contain contain_ways[] = {
    { W_none, 0 }, { W_strict, APART_WIDTH | APART_HEIGHT | APART_PLACES | APART_PAINT | APART_NUMBERS }, { W_content, APART_PLACES | APART_PAINT | APART_NUMBERS },
    { W_size, APART_WIDTH | APART_HEIGHT }, { W_inline_size, APART_WIDTH }, { W_layout, APART_PLACES }, { W_style, APART_NUMBERS }, { W_paint, APART_PAINT }, { 0 }
};

static int read_own_names(struct tokens *t, const word **result, int keeps_case) {  // "none" or "auto" is no name
    word names[17];
    int count = 0;
    for (; t->at < t->end && t->at->kind == NAME && count < 16; t->at++) {
        if (t->at->name != W_none && t->at->name != W_auto)
            names[count++] = keeps_case ? word_of(t->at->text, t->at->length) : t->at->name;
        if (!keeps_case && t->at + 1 < t->end && t->at[1].kind == MARK && t->at[1].name == ',')
            t->at++;
    }
    names[count] = 0;
    *result = count ? style_keep(names, (count + 1) * sizeof *names) : NULL;
    return 1;
}

static int read_ratio(struct tokens *t, struct making *m) {
    struct style *s = m->style;
    float a = 0, b = 1;
    int has_auto = 0;
    for (int i = 0; i < 2; i++) {
        if (t->at < t->end && t->at->kind == NAME && t->at->name == W_auto) {
            has_auto = 1;
            t->at++;
        } else if (read_number(t, &m->context, &a) && read_mark(t, '/')) {
            if (!read_number(t, &m->context, &b))
                return 0;
        }
    }
    if (!a && !has_auto)
        return 0;
    s->ratio = a > 0 && b > 0 ? a / b : 0;
    s->ratio_auto = has_auto;
    return 1;
}

enum { MOST_MOTIONS = 32 };
float motion_time(const float *list, int count, int i, float usual) { return count ? list[i % count] : usual; }

static int read_times(struct tokens *t, const struct context *c, const float **list, int *count, int is_often) {  // how often: that's a number or "infinite"
    float times[MOST_MOTIONS];
    int found = 0;
    while (t->at < t->end && found < MOST_MOTIONS) {
        struct tokens one = css_split(t, ',');
        const int is_endless = one.at < one.end && one.at->kind == NAME && one.at->name == W_infinite;
        if (is_often && is_endless)
            times[found] = INFINITY, one.at++;
        else if (!(is_often ? read_number : read_time)(&one, c, &times[found]))
            return 0;
        if (one.at < one.end)
            return 0;
        found++;
    }
    t->at = t->end;
    *list = style_keep(times, found * sizeof *times);
    *count = found;
    return 1;
}

static word name_of_motion(const struct token *t, int is_act) {  // names of animations can have big letters
    return is_act ? word_of(t->text, t->length) : style_name(t->name) ? style_name(t->name) : t->name;
}

static int read_names(struct tokens *t, struct motions *m, int is_act) {
    word names[MOST_MOTIONS];
    int found = 0;
    while (t->at < t->end && found < MOST_MOTIONS) {
        const struct tokens one = css_split(t, ',');
        if (one.at < one.end && (one.at->kind == NAME || one.at->kind == STRING))
            names[found++] = name_of_motion(one.at, is_act);
    }
    t->at = t->end;
    m->names = style_keep(names, found * sizeof *names);
    m->name_count = found;
    return found > 0;
}

static int read_motions(struct tokens *t, const struct context *c, struct motions *m, int is_act, int *stays) {  // "opacity 1s ease, width 2s", or "spin 1s infinite"
    static const word known[] = { W_alternate, W_linear, W_ease, W_ease_in, W_ease_out, W_ease_in_out, W_running, W_paused, W_normal, W_reverse,
                                  W_backwards, W_step_end, W_step_start, 0 };
    word names[MOST_MOTIONS];
    float times[3][MOST_MOTIONS];
    int found = 0;
    for (*stays = 0; t->at < t->end && found < MOST_MOTIONS; found++) {
        struct tokens one = css_split(t, ',');
        int count = 0;
        word w;
        names[found] = is_act ? W_none : W_all;
        times[0][found] = times[1][found] = 0, times[2][found] = 1;
        while (one.at < one.end) {
            if (count < 2 && read_time(&one, c, &times[count][found])) {
                count++;
            } else if (one.at->kind == FUNCTION) {
                one.at += one.at->length + 2;
            } else if (one.at->kind == NUMBER || one.at->name == W_infinite) {
                times[2][found] = one.at->kind == NUMBER ? one.at->number : INFINITY;
                one.at++;
            } else if (is_act && (one.at->name == W_forwards || one.at->name == W_both)) {
                *stays |= !found;
                one.at++;
            } else if (!read_word(&one, known, &w)) {
                if (one.at->kind == NAME)
                    names[found] = name_of_motion(one.at, is_act);
                one.at++;
            }
        }
    }
    t->at = t->end;
    *m = (struct motions){ style_keep(names, found * sizeof *names), style_keep(times[0], found * sizeof(float)), style_keep(times[1], found * sizeof(float)),
                           is_act ? style_keep(times[2], found * sizeof(float)) : NULL, found, found, found, is_act ? found : 0 };
    return found > 0;
}

static int read_border(struct tokens *t, struct making *m, const word *styles, float *width, word *style, uint32_t *color) {
    static const word widths[] = { W_thin, W_medium, W_thick, 0 };
    float w = 3, px;
    word s = W_none, name;
    uint32_t c = CURRENT;
    int has_width = 0, has_style = 0, has_color = 0;
    while (t->at < t->end) {
        if (!has_width && read_word(t, widths, &name)) {
            w = name == W_thin ? 1 : name == W_medium ? 3 : 5;
            has_width = 1;
        } else if (!has_width && read_px(t, &m->context, &px) && px >= 0) {
            w = px > 0 && px < 1 ? 1 : floorf(px);
            has_width = 1;
        } else if (!has_style && read_word(t, styles, &s)) {
            has_style = 1;
        } else if (!has_color && read_color(t, &m->context, &c)) {
            has_color = 1;
        } else {
            return 0;
        }
    }
    if (!has_width && !has_style && !has_color)
        return 0;
    *width = w;
    *style = s;
    *color = c;
    return 1;
}

int read_radii(struct tokens *t, const struct context *c, struct length values[8]) {
    for (int side = 0; side < 2; side++) {
        struct length four[4];
        int count = 0;
        while (count < 4 && read_length(t, c, NOT_NEGATIVE, &four[count]))
            count++;
        if (!count)
            return 0;
        for (int i = 0; i < 4; i++) {
            const struct length l = i < count ? four[i] : count == 1 ? four[0] : i == 3 ? four[1] : i == 2 ? four[0] : four[1];
            values[2 * i + side] = l;
            if (!side)
                values[2 * i + 1] = l;
        }
        if (!read_mark(t, '/'))
            break;
    }
    return t->at >= t->end;
}

static int read_radius(struct tokens *t, struct making *m, int corner) {
    struct length *values = &m->style->radius[2 * corner];
    if (!read_length(t, &m->context, NOT_NEGATIVE, &values[0]))
        return 0;
    values[1] = values[0];
    read_length(t, &m->context, NOT_NEGATIVE, &values[1]);
    return 1;
}

// margin, padding and others have one to four values: for all sides, or up, right, down and left.
static int read_group(struct tokens *t, struct making *m, const word *parts) {
    struct tokens values[4];
    int count = 0, sides = 0;
    while (parts[sides])
        sides++;
    while (t->at < t->end && count < sides) {
        const struct token *start = t->at;
        t->at += start->kind == FUNCTION ? start->length + 2 : 1;
        t->at = t->at < t->end ? t->at : t->end;
        values[count++] = (struct tokens){ start, t->at };
    }
    if (!count || t->at < t->end)
        return 0;
    const struct style before = *m->style;
    for (int i = 0; i < sides; i++) {
        const struct tokens value = i < count ? values[i] : i == 3 && count > 1 ? values[1] : i == 2 || count == 1 || sides == 2 ? values[0] : values[1];
        if (!apply(m, parts[i], value)) {
            *m->style = before;
            return 0;
        }
    }
    return 1;
}

static int read_columns(struct tokens *t, struct making *m) {
    float number;
    m->style->columns = 0;
    m->style->column_width.kind = AUTO;
    while (t->at < t->end) {
        if (t->at->kind == NAME && t->at->name == W_auto)
            t->at++;
        else if (read_whole(t, &m->context, &number) && number >= 1)
            m->style->columns = number;
        else if (!read_length(t, &m->context, CAN_AUTO | NOT_NEGATIVE, &m->style->column_width))
            return 0;
    }
    return 1;
}

int place_in_drawing(word property) {
    static const word names[] = { W_x, W_y, W_cx, W_cy, W_r, W_rx, W_ry, 0 };
    int i = 0;
    while (names[i] && names[i] != property)
        i++;
    return names[i] ? i : -1;
}

static int read_clip(struct tokens *t, struct making *m) {
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_auto) {
        t->at++;
        m->style->has_clip = 0;
        return 1;
    }
    if (t->at >= t->end || t->at->kind != FUNCTION || t->at->name != W_rect)
        return 0;
    struct length sides[4];
    int commas = 0;
    t->at++;
    for (int i = 0; i < 4; i++) {
        if (!read_length(t, &m->context, CAN_AUTO, &sides[i]))
            return 0;
        commas += read_mark(t, ',');
    }
    if (commas && commas != 3)
        return 0;
    t->at = t->end;
    memcpy(m->style->clip, sides, sizeof sides);
    m->style->has_clip = 1;
    return 1;
}

static int read_dashes(struct tokens *t, struct making *m) {
    float dashes[32];
    int count = 0;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_none) {
        t->at++;
        m->style->dash_count = 0;
        return 1;
    }
    while (t->at < t->end && count < 16) {
        struct length l;
        if (!read_length(t, &m->context, NOT_NEGATIVE, &l))
            return 0;
        dashes[count++] = l.px;
        read_mark(t, ',');
    }
    for (int i = 0; count % 2 && i < count; i++)  // an odd number of them goes twice
        dashes[count + i] = dashes[i];
    count *= count % 2 ? 2 : 1;
    m->style->dashes = style_keep(dashes, count * sizeof *dashes);
    m->style->dash_count = count;
    return count > 0;
}

static int is_counter(const struct token *f) {  // counter(name, type) or counters(name, "between", type)
    struct tokens in = { f + 1, f + 1 + f->length }, name = css_split(&in, ',');
    if (name.end - name.at != 1 || name.at->kind != NAME || name.at->name == W_none || is_wide(name))
        return 0;
    const struct tokens between = f->name == W_counters ? css_split(&in, ',') : name;
    if (between.end - between.at != 1 || (f->name == W_counters && between.at->kind != STRING))
        return 0;
    return in.at >= in.end || (in.end - in.at == 1 && in.at->kind == NAME) || in.at->kind == FUNCTION;
}

static int read_property(struct making *m, word property, struct tokens *t) {
    struct style *s = m->style;
    const struct context *c = &m->context;
    static const word appearances[] = { W_none, W_auto, W_button, W_textfield, W_checkbox, W_radio, W_searchfield, W_menulist, W_menulist_button,
                                        W_listbox, W_meter, W_progress_bar, W_textarea, 0 }, only_auto[] = { W_auto, 0 };
    float number;
    word w;
    struct turn turn = { .kind = W_translate };
    switch (property) {
    case W_color:
        if (!read_color(t, c, &s->color))
            return 0;
        if (s->color == CURRENT)
            s->color = m->parent->color;
        return 1;
    case W_display:
        return read_display(t, m);
    case W_font_size:
        return read_font_size(t, m);
    case W_font_family:
        return read_families(t, m);
    case W_font_weight:
        return read_weight(t, m);
    case W_font_style:
        return read_font_style(t, m);
    case W_font_stretch:
        if (css_font_width(t->at) == NOTHING)
            return 0;
        s->font_width = css_font_width(t->at++);
        return 1;
    case W_font_variation_settings:
        return read_axes(t, &s->axes, &s->axis_count, 0);
    case W_font_feature_settings:
        return read_axes(t, &s->features, &s->feature_count, 1);
    case W_line_height:
        return read_line_height(t, m);
    case W_font:
        return read_font(t, m);
    case W_font_variant: case W_font_variant_ligatures: case W_font_variant_numeric: case W_font_variant_caps:
        return read_variants(t, s, property);
    case W_margin: case W_padding: case W_inset: case W_border_width: case W_border_style: case W_border_color: case W_gap: case W_overflow:
    case W_place_content: case W_place_items: case W_place_self: case W_margin_block: case W_margin_inline: case W_padding_block: case W_padding_inline:
    case W_scroll_margin: case W_scroll_margin_block: case W_scroll_margin_inline: case W_scroll_padding: case W_scroll_padding_block: case W_scroll_padding_inline:
    case W_inset_block: case W_inset_inline: case W_border_block_width: case W_border_inline_width: case W_border_block_style:
    case W_border_inline_style: case W_border_block_color: case W_border_inline_color:
        return read_group(t, m, groups[group_of[property] - 1].parts);
    case W_border_top: case W_border_right: case W_border_bottom: case W_border_left: {
        const int side = property == W_border_top ? TOP : property == W_border_right ? RIGHT : property == W_border_bottom ? BOTTOM : LEFT;
        return read_border(t, m, line_styles, &s->border[side], &s->border_style[side], &s->border_color[side]);
    }
    case W_border: case W_border_block: case W_border_inline: {
        float width;
        uint32_t color;
        if (!read_border(t, m, line_styles, &width, &w, &color))
            return 0;
        for (int side = 0; side < 4; side++)
            if (property == W_border || (side % 2 == 0) == (property == W_border_block))
                s->border[side] = width, s->border_style[side] = w, s->border_color[side] = color;
        return 1;
    }
    case W_outline:
        if (t->at < t->end && t->at->kind == NAME && t->at->name == W_auto)
            t->at++;
        return t->at >= t->end || read_border(t, m, outline_styles, &s->outline_width, &s->outline_style, &s->outline_color);
    case W_column_rule:
        return read_border(t, m, line_styles, &s->column_rule_width, &s->column_rule_style, &s->column_rule_color);
    case W_border_radius: {
        struct length radii[8];
        if (!read_radii(t, c, radii))
            return 0;
        memcpy(s->radius, radii, sizeof radii);
        return 1;
    }
    case W_border_top_left_radius: case W_border_top_right_radius: case W_border_bottom_right_radius: case W_border_bottom_left_radius:
        return read_radius(t, m, property == W_border_top_left_radius ? 0 : property == W_border_top_right_radius ? 1
                                 : property == W_border_bottom_right_radius ? 2 : 3);
    case W_background: case W_mask:
        return read_background(t, m, property == W_mask);
    case W_background_image: case W_background_position: case W_background_size: case W_background_repeat: case W_background_attachment:
    case W_background_clip: case W_background_origin: case W_background_blend_mode: case W_mask_image: case W_mask_position: case W_mask_size: case W_mask_repeat:
    case W_mask_clip: case W_mask_origin: case W_mask_mode: case W_mask_composite:
        return read_layers(t, m, property);
    case W_background_position_x: case W_background_position_y:
        return read_position_side(t, m, property == W_background_position_y);
    case W_flex:
        return read_flex(t, m);
    case W_flex_flow:
        for (int i = 0; i < 2 && t->at < t->end; i++)
            if (!read_field(m, &fields[field_of[W_flex_direction] - 1], t) && !read_field(m, &fields[field_of[W_flex_wrap] - 1], t))
                return 0;
        return 1;
    case W_order:
        if (!read_whole(t, c, &number))
            return 0;
        s->order = number;
        return 1;
    case W_orphans: case W_widows:
        if (!read_whole(t, c, &number) || number < 1)
            return 0;
        *(property == W_orphans ? &s->orphans : &s->widows) = number;
        return 1;
    case W_z_index:
        s->has_z = read_whole(t, c, &number);
        if (!s->has_z)
            return read_word(t, CHOICES(W_auto), &w);
        s->z = number;
        return 1;
    case W_box_shadow:
        return read_shadows(t, m, &s->shadow);
    case W_text_shadow:
        return read_shadows(t, m, &s->text_shadow);
    case W_transform:
        return read_turns(t, m, &s->turns, &s->turn_count);
    case W_translate:
        if (read_word(t, CHOICES(W_none), &w)) {
            s->own_translate = NULL;
            return 1;
        }
        if (!read_length(t, c, 0, &turn.x))
            return 0;
        read_length(t, c, 0, &turn.y);
        t->at = t->end;
        s->own_translate = style_keep(&turn, sizeof turn);
        return 1;
    case W_rotate:
        turn.kind = W_rotate;
        if (read_word(t, CHOICES(W_none), &w))
            return s->own_rotate = NULL, 1;
        return read_angle(t, c, &turn.a) ? s->own_rotate = style_keep(&turn, sizeof turn), 1 : 0;
    case W_scale:
        turn.kind = W_scale;
        turn.a = 1;
        if (read_word(t, CHOICES(W_none), &w)) {
            s->own_scale = NULL;
            return 1;
        }
        if (t->at < t->end && t->at->kind == PERCENT)
            turn.a = t->at++->number / 100;
        else if (!read_number(t, c, &turn.a))
            return 0;
        turn.b = turn.a;
        if (t->at < t->end && t->at->kind == PERCENT)
            turn.b = t->at++->number / 100;
        else
            read_number(t, c, &turn.b);
        t->at = t->end;
        s->own_scale = style_keep(&turn, sizeof turn);
        return 1;
    case W_transform_origin:
        if (!read_position(t, c, &s->turn_origin))
            return 0;
        t->at = t->end;
        return 1;
    case W_object_position:
        return read_position(t, c, &s->object_position);
    case W_filter:
        return read_filters(t, m, &s->filters, &s->filter_count);
    case W_marker: case W_marker_start: case W_marker_mid: case W_marker_end: {
        struct marks marks = s->marks ? *s->marks : (struct marks){ 0 };
        const struct token *link = cut_link(*t);
        if (!link && !read_word(t, CHOICES(W_none), &w))
            return 0;
        for (int i = 0; i < 3; i++)
            if (property == W_marker || property == (i == 0 ? W_marker_start : i == 1 ? W_marker_mid : W_marker_end))
                marks.address[i] = link ? link->text : NULL, marks.length[i] = link ? link->length : 0;
        s->marks = marks.address[0] || marks.address[1] || marks.address[2] ? style_keep(&marks, sizeof marks) : NULL;
        t->at = t->end;
        return 1;
    }
    case W_backdrop_filter:
        return read_filters(t, m, &s->backdrops, &s->backdrop_count);
    case W_contain:
        for (s->contain = 0; t->at < t->end; t->at++) {
            const struct contain *way = contain_ways;
            while (way->name && way->name != t->at->name)
                way++;
            if (!way->name)
                return 0;
            s->contain |= way->apart;
        }
        return 1;
    case W_container_name:
        return read_own_names(t, &s->container_names, 1);
    case W_container:
        s->container_type = W_normal;
        return read_own_names(t, &s->container_names, 1) && (!read_mark(t, '/') || read_word(t, CHOICES(W_normal, W_inline_size, W_size), &s->container_type));
    case W_will_change:
        return read_own_names(t, &s->will_change, 0);
    case W_contain_intrinsic_width: case W_contain_intrinsic_height: case W_contain_intrinsic_size:
        read_word(t, CHOICES(W_auto), &w);  // auto: how big it was the last time. What's in it isn't left out here, so nobody knows that
        if (!read_length(t, c, CAN_NONE | NOT_NEGATIVE, property == W_contain_intrinsic_height ? &s->empty_height : &s->empty_width))
            return 0;
        if (property == W_contain_intrinsic_size) {
            s->empty_height = s->empty_width;
            read_word(t, CHOICES(W_auto), &w);
            read_length(t, c, CAN_NONE | NOT_NEGATIVE, &s->empty_height);
        }
        return 1;
    case W_x: case W_y: case W_cx: case W_cy: case W_r: case W_rx: case W_ry: {
        struct length places[7], new;
        for (int i = 0; i < 7; i++)
            places[i] = s->places ? s->places[i] : (struct length){ .kind = NONE };
        if (!read_length(t, c, CAN_AUTO, &new))
            return 0;
        places[place_in_drawing(property)] = new;
        s->places = style_keep(places, sizeof places);
        return 1;
    }
    case W_clip_path:
        if (read_word(t, CHOICES(W_none), &w)) {
            s->clip_path = (struct tokens){ 0 };
        } else {
            struct shape shape = { 0 };
            enum filling filling;
            const int is_good = cut_link(*t) || cut_shape(*t, c, (struct area){ 0, 0, 100, 100 }, (float[8]){ 0 }, &shape, &filling);
            shape_free(&shape);
            if (!is_good)
                return 0;
            s->clip_path = *t;
            t->at = t->end;
        }
        return 1;
    case W_clip:
        return read_clip(t, m);
    case W_vertical_align:
        return read_vertical(t, m);
    case W_text_decoration:
        return read_decoration(t, m);
    case W_text_decoration_line:
        return read_lines(t, s);
    case W_white_space:
        return read_white_space(t, s);
    case W_font_synthesis:
        s->fake_weight = s->fake_style = s->fake_caps = W_none;
        if (read_word(t, CHOICES(W_none), &w))
            return 1;
        while (read_word(t, CHOICES(W_weight, W_style, W_small_caps), &w))
            *(w == W_weight ? &s->fake_weight : w == W_style ? &s->fake_style : &s->fake_caps) = W_auto;
        return 1;
    case W_text_wrap:
        while (t->at < t->end)
            if (!read_word(t, CHOICES(W_wrap, W_nowrap, W_balance, W_pretty, W_stable, W_auto), &w))
                return 0;
            else
                s->text_wrap = w == W_nowrap ? W_nowrap : W_wrap, s->balances = w == W_balance;
        return 1;
    case W_cursor:
        for (; t->at < t->end; t->at++)
            if (t->at->kind == NAME)
                s->cursor = t->at->name;
        return 1;
    case W_list_style:
        return read_list_style(t, m);
    case W_list_style_type:
        return read_list_type(t, s);
    case W_list_style_image:
        return read_image(t, c, &s->list_image);
    case W_border_spacing:
        if (!read_px(t, c, &s->spacing[0]))
            return 0;
        s->spacing[1] = s->spacing[0];
        read_px(t, c, &s->spacing[1]);
        return 1;
    case W_tab_size:
        if (read_number(t, c, &number))
            return number >= 0 ? s->tab_size = number, 1 : 0;
        return read_px(t, c, &number) && number >= 0 ? s->tab_size = -number, 1 : 0;  // so many dots, not blanks
    case W_quotes:
        s->quotes = t->at;
        s->quote_count = t->at < t->end && t->at->kind == STRING ? t->end - t->at : t->at->name == W_none ? -1 : 0;
        t->at = t->end;
        return 1;
    case W_content:
        s->has_content = t->at < t->end && t->at->kind == NAME && (t->at->name == W_none || t->at->name == W_normal) ? -1 : 1;
        for (const struct token *a = t->at; a < t->end; a += a->kind == FUNCTION || a->kind == OPEN_ ? a->length + 2 : 1)
            if (a->kind == FUNCTION && (a->name == W_counter || a->name == W_counters) && !is_counter(a))
                return 0;
        s->content = *t;
        t->at = t->end;
        return 1;
    case W_counter_reset:
        return read_counts(t, m, 0, &s->counter_reset, &s->reset_count);
    case W_counter_increment:
        return read_counts(t, m, 1, &s->counter_increment, &s->increment_count);
    case W_counter_set:
        return read_counts(t, m, 0, &s->counter_set, &s->set_count);
    case W_grid_template_columns:
        return read_tracks(t, m, &s->grid_columns);
    case W_grid_template_rows:
        return read_tracks(t, m, &s->grid_rows);
    case W_grid_auto_columns:
        return read_tracks(t, m, &s->auto_columns);
    case W_grid_auto_rows:
        return read_tracks(t, m, &s->auto_rows);
    case W_grid_template_areas:
        return read_areas(t, m);
    case W_grid_template:
        return read_grid_template(t, m);
    case W_grid:
        return read_grid(t, m);
    case W_grid_auto_flow:
        return read_auto_flow(t, m);
    case W_grid_column: case W_grid_row: case W_grid_area:
        return read_grid_lines(t, m, property);
    case W_grid_column_start: case W_grid_column_end:
        return read_grid_line(t, m, &s->column[property == W_grid_column_end]);
    case W_grid_row_start: case W_grid_row_end:
        return read_grid_line(t, m, &s->row[property == W_grid_row_end]);
    case W_columns:
        return read_columns(t, m);
    case W_column_count:
        s->columns = 0;
        if (read_word(t, CHOICES(W_auto), &w))
            return 1;
        if (!read_whole(t, c, &number) || number < 1)
            return 0;
        s->columns = number;
        return 1;
    case W_line_clamp:
        s->line_clamp = 0;
        if (read_word(t, CHOICES(W_none), &w))
            return 1;
        if (!read_number(t, c, &number))
            return 0;
        s->line_clamp = number;
        return 1;
    case W_aspect_ratio:
        return read_ratio(t, m);
    case W_appearance:
        return read_word(t, appearances, &s->appearance);
    case W_color_scheme: {
        int light = 0, dark = 0;
        for (; t->at < t->end; t->at++) {
            light |= t->at->name == W_light || t->at->name == W_normal;
            dark |= t->at->name == W_dark;
        }
        s->dark = dark && (!light || screen.dark);
        return 1;
    }
    case W_fill:
        return read_ink(t, m, &s->fill);
    case W_stroke:
        return read_ink(t, m, &s->stroke);
    case W_stroke_dasharray:
        return read_dashes(t, m);
    case W_paint_order:
        s->stroke_first = t->at < t->end ? t->at->name : 0;
        t->at = t->end;
        return 1;
    case W_transition:
        return read_motions(t, c, &s->change, 0, &(int){ 0 });
    case W_transition_property:
        return read_names(t, &s->change, 0);
    case W_transition_duration:
        return read_times(t, c, &s->change.times, &s->change.time_count, 0);
    case W_transition_delay:
        return read_times(t, c, &s->change.delays, &s->change.delay_count, 0);
    case W_animation:
        return read_motions(t, c, &s->act, 1, &s->animation_stays);
    case W_animation_name:
        return read_names(t, &s->act, 1);
    case W_animation_duration:
        return read_times(t, c, &s->act.times, &s->act.time_count, 0);
    case W_animation_delay:
        return read_times(t, c, &s->act.delays, &s->act.delay_count, 0);
    case W_animation_iteration_count:
        return read_times(t, c, &s->act.counts, &s->act.counts_count, 1);
    case W_animation_fill_mode:
        s->animation_stays = t->at < t->end && (t->at->name == W_forwards || t->at->name == W_both);
        t->at = t->end;
        return 1;
    case W_all:
        return 1;
    case W_caret_color:
        return read_word(t, only_auto, &w) ? s->caret = CURRENT, 1 : read_color(t, c, &s->caret);
    case W_accent_color:
        return read_word(t, only_auto, &w) ? s->accent = 0, 1 : read_color(t, c, &s->accent);
    case W_scrollbar_width:
        s->no_bar[0] = s->no_bar[1] = t->at < t->end && t->at->name == W_none;
        t->at = t->end;
        return 1;
    // What this browser knows, but doesn't need: nothing moves in it, and it has its own pointer and bars.
    case W_resize: case W_touch_action:
    case W_scrollbar_color: case W_scrollbar_gutter: case W_text_rendering: case W_vector_effect: case W_zoom:
    case W_perspective_origin: case W_font_smooth:
    case W_border_image: case W_writing_mode:
        t->at = t->end;
        return 1;
    default:
        return 0;
    }
}

// The name that the browser uses for a property, or W_NONE if it doesn't know that.
word style_name(word property) {
    if (property >= WORD_COUNT) {  // like -webkit-mask, which is an old name for mask
        const char *name = word_text(property);
        static const char *const old[] = { "-webkit-", "-moz-", "-ms-" };
        for (int i = 0; i < 3; i++)
            if (!strncmp(name, old[i], strlen(old[i])))
                property = word_of(name + strlen(old[i]), strlen(name + strlen(old[i])));
        if (property >= WORD_COUNT)
            return 0;
        static const word new[] = { W_mask, W_mask_image, W_mask_position, W_mask_size, W_mask_repeat, W_mask_clip, W_mask_origin, W_mask_composite, W_appearance, W_line_clamp, W_box_sizing, W_flex,
            W_flex_direction, W_flex_wrap, W_flex_flow, W_flex_grow, W_flex_shrink, W_flex_basis, W_order, W_align_items, W_align_self, W_justify_content,
            W_align_content, W_transform, W_transform_origin, W_border_radius, W_box_shadow, W_filter, W_perspective, W_transform_style, W_backface_visibility, W_user_select, W_clip_path,
            W_background_clip,
            W_background_size, W_columns, W_column_count, W_column_gap, W_column_width, W_column_rule, W_column_span, W_column_break_inside, W_animation, W_animation_name, W_animation_fill_mode, W_hyphens, W_line_break,
            W_text_decoration_line, W_margin_start, W_margin_end, W_padding_start, W_tab_size, W_transition, W_transition_property, W_transition_duration,
            W_transition_delay, W_animation_duration, W_animation_delay, W_animation_iteration_count, 0 };
        const word *n = new;
        while (*n && *n != property)
            n++;
        if (!*n)
            return W_NONE;
    }
    return same_as[property] ? same_as[property] : property;
}

// Sizes in em go by the font. So these come before the others.
static uint8_t is_early[WORD_COUNT];
static const word early_ones[] = { W_font, W_font_size, W_font_family, W_font_weight, W_font_style, W_font_variant, W_font_variant_caps, W_font_variant_ligatures,
    W_font_variant_numeric, W_font_variation_settings, W_font_feature_settings, W_font_kerning, W_font_stretch, W_color, W_color_scheme,
    W_font_synthesis, W_font_synthesis_weight, W_font_synthesis_style, W_font_synthesis_small_caps, 0 };

// Applies one declaration. Returns 0 if the value makes no sense for it, and then nothing changes.
static int apply(struct making *m, word property, struct tokens value) {
    property = style_name(property);
    if (!property || value.at >= value.end || (value.end[-1].kind == MARK && value.end[-1].name == ','))  // a list never ends with a comma
        return 0;
    if (value.at + 1 == value.end && value.at->kind == NAME)
        switch (value.at->name) {
        case W_inherit: case W_initial: case W_unset: case W_revert: case W_revert_layer:
            if (property == W_all) {
                for (size_t i = 0; i < sizeof fields / sizeof *fields; i++)
                    if (fields[i].name != W_direction && is_early[fields[i].name] == !m->late)
                        reset(m, fields[i].name, value.at->name);
                for (size_t i = 0; i < sizeof more_fields / sizeof *more_fields; i++)
                    if (is_early[more_fields[i].name] == !m->late)
                        reset(m, more_fields[i].name, value.at->name);
            } else {
                reset(m, property == W_font && m->late ? W_line_height : property, value.at->name);
            }
            return 1;
        }
    struct tokens t = value;
    if (field_of[property]) {
        const struct field *f = &fields[field_of[property] - 1];
        char before[sizeof(struct length)];
        memcpy(before, (char *)m->style + f->offset, f->size);
        if (read_field(m, f, &t) && t.at >= t.end)
            return 1;
        memcpy((char *)m->style + f->offset, before, f->size);
        return 0;
    }
    const struct style before = *m->style;
    if (read_property(m, property, &t) && t.at >= t.end)
        return 1;
    *m->style = before;
    return 0;
}

// Tries a value for a property on a part that has nothing else. The style is what comes out of it.
int style_try(word property, struct tokens value, struct style *style) {
    *style = usual_style;
    struct making m = { .style = style, .parent = &usual_style, .usual = &usual_style, .context = { style, &usual_style, 0 } };
    if (!style->fonts)
        set_font(style);
    return apply(&m, property, value);
}

int style_with_font(struct tokens value, struct style *style) {
    const int makes_sense = style_try(W_font, value, style);
    set_font(style);
    return makes_sense;
}

int css_can(struct tokens t) {
    struct style style;
    struct tokens value = { t.at + 2, t.end };
    if (t.at + 1 >= t.end || t.at->kind != NAME || t.at[1].kind != MARK || t.at[1].name != ':' || !css_is_value(&value))
        return 0;
    if (t.at->name >= WORD_COUNT && t.at->text[0] == '-' && t.at->text[1] == '-')
        return t.at->length > 2;
    for (const struct token *a = value.at; a < value.end; a++)
        if (a->kind == FUNCTION && a->name == W_var)
            return 1;
    return style_try(t.at->name, value, &style);
}

static void use(struct making *m, const struct declaration *d) {
    if (!d->has_var) {
        apply(m, d->property, d->value);
        return;
    }
    token_list list = { 0 };
    const int good = replace_variables(m->style->variables, d->value, &list, 0);
    list.count = good ? list.count : 0;
    const struct tokens value = keep_tokens(&list);
    if ((!good || !apply(m, d->property, value)) && d->property < WORD_COUNT)
        reset(m, d->property == W_font && m->late ? W_line_height : same_as[d->property] ? same_as[d->property] : d->property, W_unset);
}

static uint8_t gives_look[WORD_COUNT];  // backgrounds and borders. A button or a field that has its own is drawn like any other box
static uint8_t takes_dots[WORD_COUNT];  // sizes that need no unit on an old page, like in "width: 100"

static void use_some(struct making *m, const struct source *sources, int count, int important) {
    const int plain_numbers = m->context.plain_numbers;
    for (int i = 0; i < count; i++) {
        const struct body *b = sources[i].body;
        m->order = sources[i].order;
        for (int j = 0; j < b->count; j++) {
            const word property = b->items[j].property;
            m->context.plain_numbers = plain_numbers || (page_age == OLD && property < WORD_COUNT && takes_dots[property]);
            if (b->items[j].important == important && ((property < WORD_COUNT && is_early[property]) == !m->late || property == W_font || property == W_all))
                use(m, &b->items[j]);
            if (sources[i].is_page && property < WORD_COUNT && gives_look[property])
                m->style->own_look = 1;
        }
    }
    m->context.plain_numbers = plain_numbers;
}

static void use_all(struct making *m) {
    use_some(m, m->sources, m->source_count, 0);
    use_some(m, m->strong, m->strong_count, 1);
}

// Important rules count the other way around: the first layer is the strongest one, and the browser's own rules are even stronger.
static int sort_strong(const struct source *from, int count, struct source *to) {
    const int own = count && from[count - 1].order == OF_ITSELF ? count - 1 : count;
    int all = 0, is_done = own == count;
    for (int end = own, start; end >= 0; end = start) {
        start = end - 1;
        if (!is_done && (!end || from[start].order < OF_HINTS))
            to[all] = from[own], all += from[own].body->important > 0, is_done = 1;
        while (start > 0 && from[start - 1].order >> 51 == from[start].order >> 51)
            start--;
        for (int i = max2(start, 0); i < end; i++)
            to[all] = from[i], all += from[i].body->important > 0;
    }
    return all;
}

static struct variables *new_variables(const struct variables *around, int count) {
    int room = 0;
    if (count > 8)
        for (room = 32; room < count * 2;)
            room *= 2;
    static LIST(char) place;     // the same one each time
    struct variables *v;
    const size_t size = sizeof *v + (room ? room : count) * sizeof *v->items;
    while (place.room < size)
        place.count = place.room, ADD(&place) = 0;
    v = memset(place.items, 0, size);
    v->around = around;
    v->room = room;
    return v;
}

static void set_variable(struct variables *v, word name, struct tokens value, int state) {
    if (v->room) {
        uint32_t i = name;
        while (v->items[i & (v->room - 1)].name && v->items[i & (v->room - 1)].name != name)
            i++;
        v->items[i & (v->room - 1)] = (struct variable){ name, value, state };
        return;
    }
    int i = 0;
    while (i < v->count && v->items[i].name != name)
        i++;
    v->items[i] = (struct variable){ name, value, state };
    v->count += i == v->count;
}

static int same_tokens(struct tokens a, struct tokens b) {
    if (a.end - a.at != b.end - b.at)
        return 0;
    for (; a.at < a.end && a.at != b.at; a.at++, b.at++)
        if (a.at->kind != b.at->kind || a.at->name != b.at->name || a.at->length != b.at->length || (a.at->text != b.at->text
            && (!a.at->text || !b.at->text || memcmp(a.at->text, b.at->text, a.at->kind == STRING || a.at->kind == HASH || a.at->kind == ADDRESS ? a.at->length : 0))))
            return 0;
    return 1;
}

static int is_wide(struct tokens t) {  // these words can be the value of everything
    const word w = t.at + 1 == t.end && t.at->kind == NAME ? t.at->name : 0;
    return w == W_inherit || w == W_initial || w == W_unset || w == W_revert || w == W_revert_layer;
}

static void take_over(const struct variables *around, struct variable *v) {
    if (!is_wide(v->value))
        return;
    const word w = v->value.at->name;
    const struct custom *c = css_custom(v->name);
    const struct variable *from = w == W_inherit || (w != W_initial && !(c && c->stays)) ? find_variable(around, v->name) : NULL;
    v->value = from ? from->value : c ? c->value : (struct tokens){ 0 };
    v->state = from ? from->state : v->value.at ? KNOWN : UNKNOWN;
}

static const struct token unset_value = { .kind = NAME, .name = W_unset }, initial_value = { .kind = NAME, .name = W_initial };
static const struct tokens unset = { &unset_value, &unset_value + 1 }, initial = { &initial_value, &initial_value + 1 };

static void settle(const struct variables *all, struct variable *v) {
    token_list list = { 0 };
    v->state = WAITS;
    ADD(&unsettled) = v;
    const int good = unsettled.count < 500 && replace_variables(all, v->value, &list, 0) && v->state == WAITS;
    unsettled.count--;
    list.count = good ? list.count : 0;
    v->value = keep_tokens(&list);
    v->state = good ? KNOWN : UNKNOWN;
    if (!good && css_custom(v->name))
        v->value = unset;
    take_over(all->around, v);
}

static void set_some_variables(struct variables *all, const struct source *sources, int count, int important) {
    for (int i = 0; i < count; i++) {
        const struct body *b = sources[i].body;
        for (int j = 0; b->custom && j < b->count; j++) {
            const struct declaration *d = &b->items[j];
            if (d->important == important && d->property >= WORD_COUNT && word_text(d->property)[0] == '-' && word_text(d->property)[1] == '-')
                set_variable(all, d->property, d->value, d->has_var || is_wide(d->value) ? HAS_OTHERS : KNOWN);
        }
    }
}

// Names that a rule gives to values, like --color: red. They can stand for others, which are replaced right away.
static void set_variables(struct making *m) {
    const struct variables *around = m->parent->variables;
    int own = around ? around->alone : 0;
    for (int i = 0; i < m->source_count; i++)
        own += m->sources[i].body->custom;
    if (!own)
        return;
    struct variables *all = new_variables(around, own);
    for (int i = 0; around && around->alone && i < (around->room ? around->room : around->count); i++) {
        const struct custom *c = around->items[i].name ? css_custom(around->items[i].name) : NULL;
        if (c && c->stays)
            set_variable(all, c->name, initial, HAS_OTHERS);
    }
    set_some_variables(all, m->sources, m->source_count, 0);
    set_some_variables(all, m->strong, m->strong_count, 1);
    unsettled.count = 0;
    // Now each one gets the values of those that it mentions, as they are here. Many parts have the same ones as those around
    // them, and then they can share them.
    int different = 0;
    const int slots = all->room ? all->room : all->count;
    for (int i = 0; i < slots; i++) {
        struct variable *v = &all->items[i];
        if (!v->name)
            continue;
        if (v->state == HAS_OTHERS)
            settle(all, v);
        const struct custom *c = css_custom(v->name);
        if (c && c->stays)
            all->alone += v->state != (c->value.at ? KNOWN : UNKNOWN) || !same_tokens(v->value, c->value);
        const struct variable *before = !different ? find_variable(around, v->name) : NULL;
        different |= !before || before->state != v->state || !same_tokens(before->value, v->value);
    }
    if (different)
        m->style->variables = style_keep(all, sizeof *all + slots * sizeof *all->items);
}

// Attributes that say how something looks, from the time before style sheets. They become styles.
typedef LIST(char) letters;
static void write_out(letters *text, const char *what) {
    while (*what)
        ADD(text) = *what++;
}

static void hint(letters *text, const char *property, const char *value, const char *unit) {
    write_out(text, property);
    write_out(text, ":");
    write_out(text, value);
    write_out(text, unit);
    write_out(text, ";");
}

static void hint_size(letters *text, const struct node *n, word attribute, const char *property) {  // like width="50%"
    const char *value = node_value(n, attribute), *at = value;
    char number[32];
    while (at && is_blank(*at))
        at++;
    if (!at || !is_digit(*at))
        return;
    const float size = read_float(&at, at + strlen(at));
    if (!size && attribute == W_width && node_is(n, W_table))
        return;
    snprintf(number, sizeof number, "%g", min2(size, 100000));
    hint(text, property, number, *at == '%' ? "%" : "px");
}

static void hint_color(letters *text, const char *value, const char *property) {
    size_t digits = 0;
    if (!value)
        return;
    while (is_blank(*value))
        value++;
    while (is_digit(value[digits]) || ((value[digits] | 32) >= 'a' && (value[digits] | 32) <= 'f'))
        digits++;
    if ((digits == 6 || digits == 3) && !value[digits]) {
        hint(text, property, "#", value);
        return;
    }
    if (!strpbrk(value, ";{}"))
        hint(text, property, value, "");
}

static int says(const struct node *n, word attribute, const char *text) {
    const char *value = node_value(n, attribute);
    return value && same(value, strlen(value), text);
}

static const struct node *table_around(const struct node *n) {
    while (n && !node_is(n, W_table))
        n = n->parent;
    return n;
}

static void hint_align(letters *text, const struct node *n) {
    const int is_table = node_is(n, W_table), is_picture = n->name == W_img || n->name == W_iframe || n->name == W_object || n->name == W_embed;
    if (is_table || is_picture) {
        if (says(n, W_align, "left") || says(n, W_align, "right"))
            hint(text, "float", node_value(n, W_align), "");
        else if (is_table && says(n, W_align, "center"))
            hint(text, "margin-left:auto;margin-right", "auto", "");
        else if (says(n, W_align, "top") || says(n, W_align, "middle"))
            hint(text, "vertical-align", node_value(n, W_align), "");
        return;
    }
    if (n->name == W_caption && says(n, W_align, "bottom"))
        hint(text, "caption-side", "bottom", "");
    if (n->name == W_hr) {
        if (says(n, W_align, "left"))
            hint(text, "margin-left:0;margin-right", "auto", "");
        if (says(n, W_align, "right"))
            hint(text, "margin-left:auto;margin-right", "0", "");
        return;
    }
    static const char *const ways[] = { "left", "right", "center", "justify", "middle" };
    for (int i = 0; i < 5; i++)
        if (says(n, W_align, ways[i])) {
            hint(text, "text-align", i < 3 ? "-webkit-" : "", i == 4 ? "center" : ways[i]);
            if (i == 4)
                hint(text, "text-align", "-webkit-", "center");
        }
}

static void hint_svg(letters *text, const struct node *n) {
    static const word known[] = { W_fill, W_stroke, W_stroke_width, W_fill_opacity, W_stroke_opacity, W_fill_rule, W_clip_rule, W_stroke_linecap,
        W_stroke_linejoin, W_stroke_miterlimit, W_stroke_dasharray, W_stroke_dashoffset, W_opacity, W_transform, W_font_size, W_font_family,
        W_font_weight, W_font_style, W_text_anchor, W_display, W_visibility, W_color, W_clip_path, W_stop_color, W_stop_opacity, W_overflow, W_mask, W_flood_color, W_flood_opacity,
        W_marker, W_marker_start, W_marker_mid, W_marker_end,
        W_letter_spacing, W_paint_order, W_filter, W_transform_origin, W_word_spacing, W_text_decoration, W_pointer_events, W_cursor, 0 };
    for (int i = 0; i < n->attribute_count; i++)
        for (const word *k = known; *k; k++)
            if (*k == n->attributes[i].name && !(*k == W_transform && n->name == W_svg && !n->parent) && !strpbrk(n->attributes[i].value, ";{}"))
                hint(text, word_text(*k), n->attributes[i].value, "");
    const word sizes[] = { W_width, W_height };
    for (int i = 0; i < 2 && n->name == W_svg && n->parent && n->parent->space != SVG; i++) {
        const char *size = node_value(n, sizes[i]), *at = size;
        if (size && !strpbrk(size, ";{}")) {
            read_float(&at, size + strlen(size));
            hint(text, word_text(sizes[i]), size, *at ? "" : "px");
        }
    }
}

static void hint_list(letters *text, const struct node *n) {
    static const struct { char type; const char *name; } types[] = { { '1', "decimal" }, { 'a', "lower-alpha" }, { 'A', "upper-alpha" },
                                                                    { 'i', "lower-roman" }, { 'I', "upper-roman" } };
    const char *type = node_value(n, W_type);
    for (size_t i = 0; type && i < sizeof types / sizeof *types; i++)
        if (type[0] == types[i].type && !type[1])
            hint(text, "list-style-type", types[i].name, "");
    if (says(n, W_type, "disc") || says(n, W_type, "circle") || says(n, W_type, "square") || says(n, W_type, "none"))
        hint(text, "list-style-type", type, "");
}

// Which one of these words the attribute is, or -1.
static int choice_of(const struct node *n, word attribute, const char *const *words) {
    const char *value = node_value(n, attribute);
    for (int i = 0; value && words[i]; i++)
        if (same(value, strlen(value), words[i]))
            return i;
    return -1;
}

// Which lines a table has between its cells, and at its sides.
enum { NO_RULES, GROUP_RULES, ROW_RULES, COLUMN_RULES, ALL_RULES };
static const char *const rule_words[] = { "none", "groups", "rows", "cols", "all", NULL };
static const struct { const char *name, *sides; } frames[] = {
    { "void", "hidden" }, { "above", "solid hidden hidden" }, { "below", "hidden hidden solid" }, { "hsides", "solid hidden" }, { "vsides", "hidden solid" },
    { "lhs", "hidden hidden hidden solid" }, { "rhs", "hidden solid hidden hidden" }, { "box", "solid" }, { "border", "solid" },
};

static int has_border(const struct node *table) {
    const char *border = node_value(table, W_border);
    return border && strcmp(border, "0");
}

static void hint_table(letters *text, const struct node *n) {
    const char *border = node_value(n, W_border), *color = node_value(n, W_bordercolor), *frame = node_value(n, W_frame), *style = NULL;
    const int rules = choice_of(n, W_rules, rule_words);
    hint_size(text, n, W_width, "width");
    hint_size(text, n, W_height, "height");
    hint_size(text, n, W_cellspacing, "border-spacing");
    if (has_border(n))
        hint(text, "border-width", is_digit(*border) ? border : "1", "px");
    for (size_t i = 0; frame && i < sizeof frames / sizeof *frames; i++)
        style = same(frame, strlen(frame), frames[i].name) ? frames[i].sides : style;
    if (style)
        hint(text, "border-width", "thin", "");
    else
        style = color ? "solid" : has_border(n) ? "outset" : rules >= 0 ? "hidden" : NULL;
    if (style)
        hint(text, "border-style", style, "");
    if (rules >= 0)
        hint(text, "border-collapse", "collapse", "");
    hint_color(text, color, "border-color");
    hint_color(text, node_value(n, W_bgcolor), "background-color");
}

static void hint_cell(letters *text, const struct node *n) {
    const struct node *table = table_around(n);
    const int rules = table ? choice_of(table, W_rules, rule_words) : -1, is_solid = rules >= 0 || (table && node_has(table, W_bordercolor));
    if (table)
        hint_size(text, table, W_cellpadding, "padding");
    if (rules == ALL_RULES || (rules < 0 && table && has_border(table)))
        hint(text, "border", is_solid ? "1px solid;border-color:inherit" : "1px inset;border-color:inherit", "");
    if (rules == ROW_RULES)
        hint(text, "border-width", "thin 0;border-style:solid none;border-color:inherit", "");
    if (rules == COLUMN_RULES)
        hint(text, "border-width", "0 thin;border-style:none solid;border-color:inherit", "");
    if (node_has(n, W_nowrap))
        hint(text, "white-space", "nowrap", "");
    hint_size(text, n, W_width, "width");
    hint_size(text, n, W_height, "height");
}

static void hint_ratio(letters *text, const struct node *sizes) {
    const char *wide = node_value(sizes, W_width), *high = node_value(sizes, W_height);
    if (!wide || !high || atof(wide) <= 0 || atof(high) <= 0 || strchr(wide, '%') || strchr(high, '%'))
        return;
    char ratio[64];
    snprintf(ratio, sizeof ratio, "auto %g / %g", atof(wide), atof(high));
    hint(text, "aspect-ratio", ratio, "");
}

static void hint_picture(letters *text, const struct node *n) {
    const struct node *sizes = picture_sizes(n);
    hint_size(text, sizes, W_width, "width");
    hint_size(text, sizes, W_height, "height");
    hint_size(text, n, W_hspace, "margin-left");
    hint_size(text, n, W_hspace, "margin-right");
    hint_size(text, n, W_vspace, "margin-top");
    hint_size(text, n, W_vspace, "margin-bottom");
    if (n->name == W_img && node_value(n, W_border)) {
        hint(text, "border-style", "solid", "");
        hint_size(text, n, W_border, "border-width");
    }
    if (n->name != W_iframe && n->name != W_embed && n->name != W_object)
        hint_ratio(text, sizes);
}

static void hint_font(letters *text, const struct node *n) {
    static const char *const sizes[] = { "x-small", "small", "medium", "large", "x-large", "xx-large", "xxx-large" };
    const char *size = node_value(n, W_size), *face = node_value(n, W_face);
    hint_color(text, node_value(n, W_color), "color");
    if (face && !strpbrk(face, ";{}"))
        hint(text, "font-family", face, "");
    if (size) {
        while (is_blank(*size))
            size++;
        int number = atoi(size) + (*size == '+' || *size == '-' ? 3 : 0);
        number = number < 1 ? 1 : number > 7 ? 7 : number;
        hint(text, "font-size", sizes[number - 1], "");
    }
}

// Where the rules from its own attributes go: into the memory that the part is in, unless a script has changed them.
static struct chunk *looks_of(struct node *n) {
    if (!n->looks && n->state & (IS_OWN | OWN_LOOKS))
        n->looks = chunk_new(256);
    return n->looks ? n->looks : n->chunk;
}

void style_attributes_changed(struct node *n) {
    chunk_leave(n->looks);
    n->looks = NULL;
    n->hints = n->own_style = NULL;
    n->state |= OWN_LOOKS;
    for (struct node *c = n->name == W_table ? n->first : NULL; c; c = node_next(c, n))
        c->hints = c->name == W_td || c->name == W_th ? NULL : c->hints;  // these also go by their table
}

static const struct body *hints_of(struct node *n) {
    letters text = { 0 };
    static const struct body none;
    if (n->space == SVG)
        hint_svg(&text, n);
    if (n->space == HTML && (n->attribute_count || n->name == W_td || n->name == W_th))  // a cell also goes by its table
        switch (n->name) {
        case W_table:
            hint_table(&text, n);
            break;
        case W_td: case W_th:
            hint_cell(&text, n);
            break;
        case W_tr: case W_tbody: case W_thead: case W_tfoot: case W_col: case W_colgroup:
            hint_size(&text, n, W_width, "width");
            hint_size(&text, n, W_height, "height");
            break;
        case W_img: case W_video: case W_iframe: case W_embed: case W_object: case W_input:
            if (n->name != W_input || says(n, W_type, "image"))
                hint_picture(&text, n);
            break;
        case W_canvas:
            hint_ratio(&text, n);
            break;
        case W_font: case W_basefont:
            hint_font(&text, n);
            break;
        case W_ol: case W_ul: case W_li:
            hint_list(&text, n);
            break;
        case W_hr:
            hint_size(&text, n, W_width, "width");
            hint_color(&text, node_value(n, W_color), "border-color");
            if (node_has(n, W_noshade) || node_value(n, W_color))
                hint(&text, "border-style:solid;background-color", node_value(n, W_color) ? node_value(n, W_color) : "gray", "");
            hint_size(&text, n, W_size, "height");
            break;
        case W_br:
            if (says(n, W_clear, "all") || says(n, W_clear, "both"))
                hint(&text, "clear", "both", "");
            else if (says(n, W_clear, "left") || says(n, W_clear, "right"))
                hint(&text, "clear", node_value(n, W_clear), "");
            break;
        case W_body:
            hint_color(&text, node_value(n, W_text), "color");
            break;
        }
    if (n->space == HTML && n->attribute_count) {
        const int is_table = n->name == W_table || n->name == W_td || n->name == W_th || n->name == W_tr || n->name == W_tbody
                             || n->name == W_thead || n->name == W_tfoot || n->name == W_col || n->name == W_colgroup;
        const char *picture = node_value(n, W_background), *valign = node_value(n, W_valign);
        if (is_table || n->name == W_body) {
            hint_color(&text, node_value(n, W_bgcolor), "background-color");
            if (picture && !strpbrk(picture, "\"\n\\")) {
                write_out(&text, "background-image:url(\"");
                write_out(&text, picture);
                write_out(&text, "\");");
            }
        }
        if (is_table && valign && !strpbrk(valign, ";{}"))
            hint(&text, "vertical-align", valign, "");
        if (node_value(n, W_align) && n->name != W_col && n->name != W_colgroup)
            hint_align(&text, n);
        if (says(n, W_dir, "rtl") || says(n, W_dir, "ltr"))
            hint(&text, "direction", node_value(n, W_dir), "");
        else if (says(n, W_dir, "auto"))
            hint(&text, "direction", node_is_rtl(n) ? "rtl" : "ltr", "");
    }
    struct chunk *before = text.count ? read_into(looks_of(n)) : NULL;
    const struct body *body = text.count ? css_body(pool_copy(read_pool(), text.items, text.count), text.count) : &none;
    if (text.count)
        read_into(before);
    free(text.items);
    return body;
}

static int how_far_apart(const struct style *s) {
    static const word moves[] = { W_transform, W_translate, W_rotate, W_scale, W_perspective, W_filter, W_backdrop_filter, W_contain, 0 };
    static const word wholes[] = { W_opacity, W_z_index, W_clip_path, W_mask, W_mask_image, W_isolation, W_mix_blend_mode, W_position, 0 };
    int apart = s->contain;
    switch (s->display) {
    case W_inline: case W_contents: case W_none: case W_ruby: case W_table_row: case W_table_row_group: case W_table_header_group: case W_table_footer_group:
    case W_table_column: case W_table_column_group:
        return apart & APART_NUMBERS;
    }
    if (s->content_visibility != W_visible)
        apart |= APART_PLACES | APART_PAINT | (s->content_visibility == W_hidden ? APART_WIDTH | APART_HEIGHT : 0);
    if (s->container_type != W_normal)
        apart |= OWN_FLOW | APART_WIDTH | (s->container_type == W_size ? APART_HEIGHT : 0);
    if (s->display == W_table || s->display == W_inline_table || s->display == W_table_cell)
        apart &= ~(APART_WIDTH | APART_HEIGHT);
    if (apart & (APART_PLACES | APART_PAINT))
        apart |= HOLDS_AWAY | IS_WHOLE | OWN_FLOW;
    if (s->perspective.kind != NONE || s->backdrop_count || s->transform_style != W_flat)
        apart |= HOLDS_AWAY | IS_WHOLE;
    for (const word *w = s->will_change; w && *w; w++)
        for (int i = 0; i < 8; i++)
            apart |= moves[i] == style_name(*w) ? HOLDS_AWAY | IS_WHOLE : wholes[i] == style_name(*w) ? IS_WHOLE : 0;
    return apart;
}

// The lines of the parts around a block go by the letters of that block.
static const struct underline *underlines_for(const struct style *s, const struct underline *u) {
    if (!u)
        return NULL;
    struct underline new = *u;
    new.font_size = s->font_size, new.fonts = s->fonts, new.next = underlines_for(s, u->next);
    return style_keep(&new, sizeof new);
}

// The last touches, once everything is applied.
static void finish(struct making *m, int is_root) {
    struct style *s = m->style;
    const int leaves = s->position == W_absolute || s->position == W_fixed;
    const int is_back = m->parent && m->parent->direction == W_rtl;
    if (s->floats == W_inline_start || s->floats == W_inline_end)
        s->floats = (s->floats == W_inline_start) != is_back ? W_left : W_right;
    if (s->clear == W_inline_start || s->clear == W_inline_end)
        s->clear = (s->clear == W_inline_start) != is_back ? W_left : W_right;
    if (leaves)
        s->floats = W_none;
    int has_mask = 0;
    for (int i = 0; s->mask && i < s->mask->image_count; i++)
        has_mask |= s->mask->images[i].kind != NO_IMAGE;
    if (!has_mask)
        s->mask = NULL;
    // The boxes in a flex box or a grid stand for themselves, too. One with "contents" has no box, so what's in it counts.
    const word around = m->parent->display;
    s->is_flex_item = !leaves && (around == W_flex || around == W_grid || around == W_inline_flex || around == W_inline_grid
                                  || (around == W_contents && m->parent->is_flex_item));
    s->was_inline = !strncmp(word_text(s->display), "inline", 6);
    if (leaves || s->floats != W_none || is_root || s->is_flex_item || (!styled_pseudo && node_is(m->node, W_legend)))
        switch (s->display) {
        case W_inline: case W_inline_block: case W_table_row: case W_table_cell: case W_table_row_group: case W_table_header_group:
        case W_table_footer_group: case W_table_column: case W_table_column_group: case W_table_caption: case W_ruby:
            s->display = W_block;
            break;
        case W_inline_flex: case W_inline_grid: case W_inline_table: case W__webkit_inline_box:
            s->display = s->display == W_inline_flex ? W_flex : s->display == W_inline_grid ? W_grid : s->display == W_inline_table ? W_table : W__webkit_box;
            break;
        case W_contents:
            s->display = is_root ? W_block : W_contents;
        }
    if ((s->overflow_x == W_visible || s->overflow_x == W_clip) != (s->overflow_y == W_visible || s->overflow_y == W_clip)) {
        s->overflow_x = s->overflow_x == W_visible ? W_auto : s->overflow_x == W_clip ? W_hidden : s->overflow_x;
        s->overflow_y = s->overflow_y == W_visible ? W_auto : s->overflow_y == W_clip ? W_hidden : s->overflow_y;
    }
    for (int side = 0; side < 4; side++) {
        if (s->border_style[side] == W_none || s->border_style[side] == W_hidden)
            s->border[side] = 0;
    }
    if (s->column_rule_style == W_none || s->column_rule_style == W_hidden)
        s->column_rule_width = 0;
    s->by_text = 0;
    for (size_t i = 0; i < OWN_COLORS; i++) {
        uint32_t *color = (uint32_t *)((char *)s + own_colors[i]);
        s->by_text |= (*color == CURRENT) << i;
        *color = real_color(*color, s);
    }
    s->shadow = with_colors(s->shadow, s);
    s->text_shadow = with_colors(s->text_shadow, s);
    s->apart = how_far_apart(s);
    s->opacity = s->opacity < 0 ? 0 : s->opacity > 1 ? 1 : s->opacity;
    if (s->text_align == W_match_parent || s->text_align == W__webkit_match_parent)
        s->text_align = m->parent->text_align;
    if (s->text_align == W__internal_center)  // the headings of a table are in the middle, unless something around them says more
        s->text_align = m->parent->text_align == W_start ? W_center : m->parent->text_align;
    // An underline also goes below the text of other parts in this one, but not below what has a place of its own.
    const int is_boxless = s->display == W_contents;
    if (!is_boxless && (leaves || s->floats != W_none || s->display == W_inline_block || s->display == W_inline_flex || s->display == W_inline_table
                        || s->display == W_inline_grid))
        s->underlines = NULL;
    else if (!is_boxless && s->display != W_inline && s->underlines && (s->fonts != m->parent->fonts || s->font_size != m->parent->font_size))
        s->underlines = underlines_for(s, s->underlines);
    if (s->line_more && !is_boxless) {
        const struct underline new = { s->line_more, s->line_style, s->line_color, s->font_size, s->line_size, s->line_offset, s->fonts, s->underlines };
        s->underlines = style_keep(&new, sizeof new);
    }
}

// @container and units like cqw. Sizes come from the last layout. If they aren't right any more, everything gets another look.
int style_asks_for_rooms;            // whether something on the page does

static const struct node *room_for(const struct node *n, word pseudo, word name, int is_wide, int is_high) {
    for (n = pseudo ? n : shown_parent(n); n; n = shown_parent(n)) {
        const struct style *s = n->kind == ELEMENT ? n->style : NULL;
        const word *own = s ? s->container_names : NULL;
        while (own && *own && *own != name)
            own++;
        if (s && (!name || (own && *own)) && (is_high ? s->container_type == W_size : !is_wide || s->container_type != W_normal))
            break;
    }
    style_asks_for_rooms |= n && (is_wide || is_high);
    return n;
}

static int fits_one(const struct asks *a, const struct node *n, word pseudo) {
    const struct node *room = room_for(n, pseudo, a->name, a->is_wide, a->is_high);
    return room && ((!a->is_wide && !a->is_high) || room->room_w)
           && css_is_true(a, &(struct room){ room->room_w - 1, room->room_h - 1, room->style->font_size, room->style });
}

int css_fits(const struct asks *a, const struct node *n, word pseudo) {
    int is = 1;
    for (; a && is; a = a->around) {
        is = 0;
        for (const struct asks *o = a; o && !is; o = o->other)
            is = fits_one(o, n, pseudo);
    }
    return is;
}

float style_room(int is_high) {
    goes_by_room = 1;
    const struct node *room = styled ? room_for(styled, styled_pseudo, 0, !is_high, is_high) : NULL;
    return room && room->room_w ? (is_high ? room->room_h : room->room_w) - 1 : is_high ? screen.high : screen.wide;
}

int style_says(const struct style *s, struct tokens t) {
    const struct variable *v = t.at < t.end ? find_variable(s->variables, t.at->name) : NULL;
    const int is_there = v && v->state == KNOWN && v->value.at < v->value.end;
    return t.end - t.at < 3 ? is_there : is_there && same_tokens(v->value, (struct tokens){ t.at + 2, t.end });
}

static struct style *share_style(const struct style *s) { return (struct style *)style_keep(s, sizeof *s); }

struct style *style_anonymous(const struct style *around, word display) {
    struct style *s = pool_take(&layout_pool, sizeof *s);
    *s = usual_style;
    memcpy(s, around, OFFSET(own));
    s->display = display;
    memset(s->border, 0, sizeof s->border);
    s->outline_width = s->column_rule_width = 0;
    return s;
}

void (*style_watcher)(const struct looked *seen, size_t count, int has_animations);
static LIST(struct looked) seen;
static int FLEETING has_animations;

static void note_more(struct node *n, word pseudo) {
    struct node *around = !takes_more ? NULL : pseudo ? n : shown_parent(n);
    if (around)
        around->asked |= PASSES_MORE;
}

static struct style *make_style(struct node *n, const struct style *around, word pseudo) {
    struct match *matches;
    styled = n;
    styled_pseudo = pseudo;
    size_t count = css_find(n, pseudo, &matches);
    if (pseudo && !count)
        return NULL;
    struct style new, *s = &new;
    struct source list[256], *sources = 2 * (count + 3) <= 256 ? list : pool_take(&style_pool, 2 * (count + 3) * sizeof *sources), *strong = &sources[count + 3];
    int sources_count = 0;
    size_t i = 0;
    for (; i < count && !(matches[i].order >> 61); i++)
        sources[sources_count++] = (struct source){ matches[i].body, 0, matches[i].order };
    if (!pseudo) {
        if (!n->hints)
            n->hints = hints_of(n);
        if (n->hints->count)
            sources[sources_count++] = (struct source){ n->hints, 0, OF_HINTS };
    }
    for (; i < count; i++)
        sources[sources_count++] = (struct source){ matches[i].body, 1, matches[i].order };
    const char *own = pseudo ? NULL : node_value(n, W_style), *moved = pseudo ? NULL : node_value(n, W_MOVED);
    if ((own || moved) && !n->own_style) {
        struct chunk *before = read_into(looks_of(n));
        if (own && moved) {
            const size_t size = strlen(own) + strlen(moved) + 2;
            char *both = pool_take(read_pool(), size);
            snprintf(both, size, "%s;%s", own, moved);
            moved = both;
        }
        own = moved ? moved : own;
        n->own_style = css_body(own, strlen(own));
        read_into(before);
    }
    if (n->own_style && !pseudo)
        sources[sources_count++] = (struct source){ n->own_style, 1, OF_ITSELF };
    const int is_root = n->parent && n->parent->kind == DOCUMENT && !pseudo, is_drawn = n->space == SVG && !(n->name == W_svg && n->parent && n->parent->space == HTML);
    const int can_share = all_kept == of_page && !is_root && (pseudo || (!n->own_style && !n->hints->count && !(n->state & IS_ABOVE)));
    uint64_t hash = mix(mix((uintptr_t)around, pseudo), (uint64_t)root_font_size << 32 ^ (is_drawn | (n->space == SVG) << 1 | (!pseudo && node_is(n, W_legend)) << 2));
    for (int i = 0; i < sources_count; i++)
        hash = mix(hash, (uintptr_t)sources[i].body ^ sources[i].order >> 51 << 48);
    struct made **place = &all_made[hash % PLACES_FOR_KEPT], *known = can_share ? *place : NULL;
    while (known && (known->hash != hash || known->around != around))
        known = known->next;
    takes_more = known && known->takes_more, goes_by_room = 0;
    if (known) {
        note_more(n, pseudo);
        styled = NULL;
        return known->style;
    }
    struct making m = { .style = s, .parent = around, .usual = &usual_style, .context = { s, around, n->space == SVG }, .node = n, .sources = sources,
                        .source_count = sources_count, .strong = strong, .strong_count = sort_strong(sources, sources_count, strong) };
    for (const struct frames *f = NULL;;) {
        new = usual_style;
        memcpy(s, around, OFFSET(own));
        if (pseudo == W_marker)
            s->text_transform = W_none;
        if (is_drawn)
            s->turn_origin = (struct position){ 0 };
        set_variables(&m);
        m.late = 0;
        use_all(&m);
        if (s->size_word)
            set_size_by_word(s);
        else if (!s->size_is_fixed && is_mono(s) != is_mono(around))
            s->font_size *= is_mono(s) ? 13 / 16.0f : 16 / 13.0f;
        if (wants_other_fonts(s, around))
            set_font(s);
        m.late = 1;
        use_all(&m);
        // Nothing moves here. So what an animation leads to is there right away. shortcut: only for the first one of several
        if (f || !s->act.name_count || !s->animation_stays || !(f = css_frames(n, s->act.names[0])) || !f->last)
            break;
        sources[m.source_count++] = (struct source){ f->last, 1, OF_ITSELF };  // once more, together with that
    }
    if (n->state & IS_ABOVE && !pseudo && s->position != W_fixed)
        s->position = W_absolute;
    finish(&m, is_root);
    has_animations |= s->act.name_count > 0;
    styled = NULL;
    note_more(n, pseudo);
    struct style *made = share_style(s);
    if (can_share && !goes_by_room && !s->act.name_count) {
        struct made *new = pool_take(&style_pool, sizeof *new);
        *new = (struct made){ *place, hash, around, made, takes_more };
        *place = new;
    }
    return made;
}

void style_forget(struct node *n) {
    n->stale = 0;
    n->style = n->before_style = n->after_style = n->marker_style = n->placeholder_style = n->letter_style = NULL;
}

const struct style *style_plain(const struct style *around) {
    struct style new = usual_style;
    memcpy(&new, around, OFFSET(own));
    return share_style(&new);
}

// The older way to hide the bars that show how far something was scrolled.
static struct style *without_bars(struct node *n, struct style *s) {
    const int scrolls = s->overflow_x == W_auto || s->overflow_x == W_scroll || s->overflow_y == W_auto || s->overflow_y == W_scroll;
    const struct style *bar = scrolls || n == now.page.html || n == now.page.body ? make_style(n, s, W__webkit_scrollbar) : NULL;
    if (!bar)
        return s;
    struct style new = *s;
    new.no_bar[0] |= bar->display == W_none || (bar->height.kind == FIXED && bar->height.px <= 0);
    new.no_bar[1] |= bar->display == W_none || (bar->width.kind == FIXED && bar->width.px <= 0);
    return share_style(&new);
}

// What the parts in this one get their styles from.
static const struct style *inner_style(const struct node *n, const struct style *s) {
    if (!node_is(n, W_details))
        return s;
    struct style block = *style_plain(s);  // there's another box around what's in it
    block.display = W_block;
    return share_style(&block);
}

static void find_rules(const struct node *n) {  // if it has an inside
    struct node *shadow = node_shadow(n);
    if (shadow && !shadow->rules)
        shadow->rules = page_rules_in(shadow);
}

static void forget_all(struct node *top) {  // and what's in it
    for (struct node *n = top; n; n = shown_next(n, top)) {
        if (n->style && style_watcher)
            ADD(&seen) = (struct looked){ n, n->style };
        style_forget(n);
    }
}

static void style_itself(struct node *top, const struct style *around) {
    find_rules(top);
    struct style *s = top->style = without_bars(top, make_style(top, around, 0));
    if (top->parent && top->parent->kind == DOCUMENT)
        root_font_size = s->font_size;
    page_steps(50);
    if (s->display == W_none)
        return;
    top->before_style = make_style(top, s, W_before);
    top->after_style = make_style(top, s, W_after);
    if (s->display == W_list_item)
        top->marker_style = make_style(top, s, W_marker);
    if (node_has(top, W_placeholder))
        top->placeholder_style = make_style(top, s, W_placeholder);
    if (top->state & IS_ABOVE)
        top->placeholder_style = make_style(top, s, W_backdrop);
    top->letter_style = make_style(top, s, W_first_letter);
    if (top->space == SVG && top->name == W_use)
        svg_copy(top);
}

// Whether what's in a part still looks the same if it has style b now, instead of a. The same style is always in the same place.
static int passes_the_same(const struct node *n, const struct style *a, const struct style *b) {
    return a == b || (!memcmp(a, b, OFFSET(own)) && !(n->asked & PASSES_MORE) && a->display == b->display && a->is_flex_item == b->is_flex_item
                      && a->container_type == b->container_type && a->container_names == b->container_names);
}

static int FLEETING is_different;    // whether a part has another style than before

static void style_part(struct node *top, const struct style *around, int is_all) {  // only what's stale, or all of it
    static int FLEETING depth;
    if (!is_all && !top->stale && top->style)
        return;
    const int who = !is_all && top->stale & ASKS_AGAIN ? css_ask_again(top) : 0;
    top->stale |= (who & ITSELF ? ITS_STYLE : 0) | (who & INNER ? ALL_STYLES : 0);
    for (struct node *n = who & NEIGHBORS ? top->after : NULL; n; n = n->after)
        n->stale |= ALL_STYLES;  // it's their turn after this one
    const struct node before = *top;
    is_all |= !before.style || before.stale & ALL_STYLES;
    if (is_all || before.stale & ITS_STYLE) {
        if (before.style && style_watcher)
            ADD(&seen) = (struct looked){ top, before.style };
        style_forget(top);
        style_itself(top, around);
        is_different |= top->style != before.style || top->before_style != before.before_style || top->after_style != before.after_style
                        || top->marker_style != before.marker_style || top->letter_style != before.letter_style || top->placeholder_style != before.placeholder_style;
        is_all = is_all || !passes_the_same(top, before.style, top->style);
    }
    top->stale = 0;
    const int is_hidden = top->style->display == W_none || depth > 600, is_closed = node_is(top, W_details) && !node_has(top, W_open);
    int has_title = 0;
    if (is_hidden && (!before.style || before.style->display == W_none))
        return;
    depth++;
    css_enter(top);
    const struct style *inner = inner_style(top, top->style);
    for (struct node *n = shown_first(top); n; n = shown_after(n))
        if (n->kind == ELEMENT && !is_hidden && (!is_closed || (n->name == W_summary && !has_title++)))
            style_part(n, inner, is_all);
        else if (n->style)
            forget_all(n);
    css_leave(top);
    depth--;
}

const struct style *style_hidden(struct node *n, word pseudo) {
    struct node *around = shown_parent(n);
    if (n->style && (!pseudo || n->style->display != W_none))
        return !pseudo ? n->style : pseudo == W_before ? n->before_style : pseudo == W_after ? n->after_style : n->marker_style;
    if (!around || around->kind != ELEMENT)
        return NULL;
    if (last_hidden.node == n && last_hidden.pseudo == pseudo && last_hidden.version == page_version)
        return last_hidden.style;
    const struct style *outer = pseudo ? style_hidden(n, 0) : style_hidden(around, 0);
    if (!outer)
        return NULL;
    find_rules(n);
    css_start(0);
    for (const struct node *a = around; a && a->kind == ELEMENT; a = shown_parent(a))
        css_enter(a);
    const struct style *s = make_style(n, pseudo ? outer : inner_style(around, outer), pseudo);
    for (const struct node *a = around; a && a->kind == ELEMENT; a = shown_parent(a))
        css_leave(a);
    last_hidden = (typeof(last_hidden)){ n, s, page_version, pseudo };
    return s;
}

static size_t usual_size;            // of the memory for styles, right after everything got a new one

void style_page(struct page *page) {
    css_start(1);
    last_hidden.node = NULL;
    seen.count = 0;
    for (struct node *n = page->root; n; n = node_next(n, NULL)) {
        if (n->style && style_watcher)
            ADD(&seen) = (struct looked){ n, n->style };
        style_forget(n);
        n->state &= ~ALL_MATTER;
        n->asked = 0;
    }
    struct pool never_painted = { 0 };
    *(old_styles.blocks ? &never_painted : &old_styles) = style_pool;
    style_pool = (struct pool){ 0 };
    memset(of_page, 0, sizeof of_page);
    memset(all_made, 0, sizeof all_made);
    page_age = page->age;
    root_font_size = 16;
    if (!usual_style.fonts)
        set_font(&usual_style);
    usual_style.dark = screen.dark;
    usual_style.color = 0xff000000;
    has_animations = style_asks_for_rooms = 0;
    if (page->html)
        style_part(page->html, &usual_style, 1);
    if (style_watcher)
        style_watcher(seen.items, seen.count, has_animations);
    pool_empty(&never_painted);
    usual_size = style_pool.size;
}

int style_rest(struct page *page) {
    css_start(0);
    last_hidden.node = NULL;
    seen.count = 0;
    is_different = 0;
    if (style_pool.size > 2 * usual_size + (4 << 20)) {  // old styles only go away when all of them do
        style_page(page);
        return 1;
    }
    if (page->html)
        style_part(page->html, &usual_style, 0);
    if (style_watcher)
        style_watcher(seen.items, seen.count, has_animations);
    return is_different;
}

// The page's own rules and styles wait while a drawing gets its own.
static struct { struct pool styles; float font_size; int age; } waiting;
static int FLEETING is_waiting;

static void go_back_to_page(void) {
    all_kept = of_page;
    root_font_size = waiting.font_size;
    page_age = waiting.age;
    css_aside(NULL);
    drawing_pool = style_pool;
    style_pool = waiting.styles;
    is_waiting = 0;
}

void style_rescue(void) {
    if (is_waiting)
        go_back_to_page();
}

void style_drawing(struct node *svg) {
    waiting = (typeof(waiting)){ style_pool, root_font_size, page_age };
    is_waiting = 1;
    style_pool = drawing_pool;
    LIST(struct sheet *) sheets = { 0 };
    for (struct node *n = svg; n; n = node_next(n, svg)) {
        style_forget(n);
        size_t length = 0;
        for (const struct node *t = n->kind == ELEMENT && n->name == W_style ? n->first : NULL; t; t = t->after)
            length += t->length;
        if (!length)
            continue;
        char *text = pool_take(read_pool(), length + 1);
        node_text(n, text, length + 1);
        ADD(&sheets) = css_sheet(text, length, "", 1);
    }
    css_aside(css_scope_of(sheets.items, sheets.count));  // it stays as long as the page
    free(sheets.items);
    all_kept = of_drawings;
    root_font_size = 16;
    page_age = MODERN;
    style_part(svg, &usual_style, 1);
    go_back_to_page();
}

extern const char browser_css[], browser_css_end[];

// Properties that don't matter here. Scripts still can write them, and see what's usual.
const struct unused style_unused[] = {
    { "auto", "alignment-baseline color-rendering dominant-baseline font-optical-sizing forced-color-adjust hyphenate-character hyphenate-limit-chars image-rendering overflow-anchor "
              "overscroll-behavior overscroll-behavior-block overscroll-behavior-inline overscroll-behavior-x overscroll-behavior-y scroll-behavior "
              "shape-rendering text-justify text-size-adjust "
              "text-underline-position "
              "-webkit-font-smoothing -webkit-locale -webkit-user-drag -webkit-text-size-adjust" },
    { "none", "border-image-source font-size-adjust marker-end marker-mid "
              "marker-start scroll-snap-align scroll-snap-type shape-outside text-combine-upright text-emphasis-style -webkit-box-reflect -webkit-text-security" },
    { "0px", "baseline-shift shape-margin -webkit-text-stroke-width" },
    { "normal", "animation-direction -webkit-animation-direction font-palette font-variant-alternates font-variant-east-asian "
                "font-variant-position scroll-snap-stop transition-behavior" },
    { "ease", "animation-timing-function -webkit-animation-timing-function transition-timing-function -webkit-transition-timing-function" },
    { "running", "animation-play-state -webkit-animation-play-state" }, { "replace", "animation-composition" }, { "1", "border-image-width" },
    { "0", "border-image-outset shape-image-threshold" }, { "100%", "border-image-slice" }, { "visible", "overflow-block overflow-inline" },
    { "stretch", "border-image-repeat" }, { "rgb(0, 0, 0)", "text-emphasis-color -webkit-text-stroke-color" }, { "slice", "box-decoration-break -webkit-box-decoration-break" },
    { "over", "ruby-position text-emphasis-position" }, { "srgb", "color-interpolation" }, { "linearrgb", "color-interpolation-filters" },
    { "from-image", "image-orientation" }, { "rgb(255, 255, 255)", "lighting-color" },
    { "luminance", "mask-type" }, { "economy", "print-color-adjust -webkit-print-color-adjust" }, { "mixed", "text-orientation" },
    { "rgba(0, 0, 0, 0.18)", "-webkit-tap-highlight-color" }, { 0 }
};

const char *style_usual(word property) {
    for (const struct unused *u = style_unused; u->names; u++)
        if (is_listed(u->names, word_text(property)))
            return u->usual;
    return NULL;
}

int style_covers(word group, word property) {
    for (const word *part = style_parts(group); part && *part; part++)
        if (*part == property || style_covers(*part, property))
            return 1;
    return !group || group == W_all || group == property;
}

void style_compare(const struct style *a, const struct style *b, word group, void (*tell)(word property)) {
    const char *x = (const char *)a, *y = (const char *)b;
    word last = 0;
    for (size_t i = 0; i < sizeof fields / sizeof *fields; i++)
        if (memcmp(x + fields[i].offset, y + fields[i].offset, fields[i].size) && style_covers(group, fields[i].name))
            tell(fields[i].name);
    for (size_t i = 0; i < sizeof more_fields / sizeof *more_fields; i++)
        if (more_fields[i].name != last && memcmp(x + more_fields[i].offset, y + more_fields[i].offset, more_fields[i].size) && style_covers(group, more_fields[i].name))
            tell(last = more_fields[i].name);
}

int style_knows(word property) {
    static const word others[] = { W_mask_position, W_mask_size, W_mask_repeat, W_mask_clip, W_mask_origin, W_mask_mode, W_mask_composite, W_background_position_x, W_background_position_y, 0 };
    const struct token nonsense = { .kind = NAME, .text = "x", .length = 1 };
    struct style style;
    if (field_of[property] || group_of[property] || same_as[property])
        return 1;
    for (size_t i = 0; i < sizeof more_fields / sizeof *more_fields; i++)
        if (more_fields[i].name == property)
            return 1;
    for (const word *w = others; *w; w++)
        if (*w == property)
            return 1;
    return style_try(property, (struct tokens){ &nonsense, &nonsense + 1 }, &style);  // those that don't matter here take anything
}

void style_prepare(void) {
    colors_start();
    memset(field_of, 0, sizeof field_of);
    for (size_t i = 0; i < sizeof fields / sizeof *fields; i++)
        field_of[fields[i].name] = i + 1;
    for (size_t i = 0; i < sizeof groups / sizeof *groups; i++)
        group_of[groups[i].name] = i + 1;
    for (size_t i = 0; i < sizeof other_names / sizeof *other_names; i++)
        same_as[other_names[i].name] = other_names[i].same;
    for (word w = 1; w < WORD_COUNT; w++)
        gives_look[w] = !strncmp(word_text(w), "background", 10) || (!strncmp(word_text(w), "border", 6) && w != W_border_spacing && w != W_border_collapse);
    static const word sizes[] = { W_width, W_height, W_min_width, W_min_height, W_max_width, W_max_height, W_top, W_right, W_bottom, W_left, W_margin,
        W_margin_top, W_margin_right, W_margin_bottom, W_margin_left, W_padding, W_padding_top, W_padding_right, W_padding_bottom, W_padding_left,
        W_font_size, W_letter_spacing, W_word_spacing, W_text_indent, W_vertical_align, W_border_width, W_border_spacing, 0 };
    for (const word *w = sizes; *w; w++)
        takes_dots[*w] = 1;
    for (const word *w = early_ones; *w; w++)
        is_early[*w] = 1;
    static const word families[] = { W_serif, 0 };
    static const struct position middle = { { .part = 0.5f }, { .part = 0.5f } };
    static const struct length automatic = { .kind = AUTO }, none = { .kind = NONE };
    struct style *s = &usual_style;
    *s = (struct style){
        .color = 0xff000000, .text_fill = CURRENT, .caret = CURRENT, .families = families, .font_size = 16, .size_word = 4, .line_height = NOTHING, .line_factor = NOTHING, .tab_size = 8, .weight = 400,
        .text_align = W_start, .text_align_last = W_auto, .text_transform = W_none, .white_space = W_collapse, .text_wrap = W_wrap,
        .word_break = W_normal, .line_break = W_auto, .hyphens = W_manual, .skip_ink = W_auto, .overflow_wrap = W_normal, .visibility = W_visible, .cursor = W_auto, .direction = W_ltr, .list_type = W_disc,
        .list_position = W_outside, .border_collapse = W_separate, .caption_side = W_top, .empty_cells = W_show, .pointer_events = W_auto, .user_select = W_auto,
        .fill = { .kind = INK, .color = 0xff000000 }, .stroke_width.px = 1, .fill_opacity = 1, .stroke_opacity = 1, .miter = 4, .fill_rule = W_nonzero,
        .clip_rule = W_nonzero, .line_cap = W_butt, .line_join = W_miter, .text_anchor = W_start, .kerning = W_auto, .display = W_inline, .position = W_static,
        .floats = W_none, .clear = W_none, .box_sizing = W_content_box, .overflow_x = W_visible, .overflow_y = W_visible, .text_overflow = W_clip,
        .unicode_bidi = W_normal, .flex_direction = W_row, .flex_wrap = W_nowrap, .justify_content = W_normal, .align_items = W_normal,
        .align_self = W_auto, .align_content = W_normal, .justify_items = W_normal, .justify_self = W_auto, .auto_flow = W_row, .table_layout = W_auto,
        .object_fit = W_fill, .break_inside = W_auto, .break_before = W_auto, .break_after = W_auto, .column_span = W_none, .font_width = 100, .fake_weight = W_auto, .fake_style = W_auto, .fake_caps = W_auto, .column_fill = W_balance, .orphans = 2, .widows = 2, .isolation = W_auto, .column_rule_style = W_none, .content_visibility = W_visible, .appearance = W_none,
        .container_type = W_normal, .empty_width = none, .empty_height = none, .perspective = none, .transform_style = W_flat, .backface_visibility = W_visible, .mix_blend_mode = W_normal,
        .width = automatic, .height = automatic, .min_width = automatic, .min_height = automatic, .max_width = none, .max_height = none,
        .basis = automatic, .inset = { automatic, automatic, automatic, automatic }, .scroll_padding = { automatic, automatic, automatic, automatic },
        .shrink = 1, .opacity = 1, .row_gap = automatic,
        .column_gap = automatic, .column_width = automatic, .column_rule_color = CURRENT, .column_rule_width = 3, .turn_origin = middle, .turn_box = W_view_box,
        .object_position = middle, .outline_width = 3, .outline_style = W_none, .outline_color = CURRENT, .vertical_align = W_baseline, .line = W_none,
        .line_style = W_solid, .line_color = CURRENT, .line_size = automatic, .line_offset = automatic, .stop_color = 0xff000000, .stop_opacity = 1,
    };
    for (int side = 0; side < 4; side++) {
        s->border[side] = 3;
        s->border_style[side] = W_none;
        s->border_color[side] = CURRENT;
    }
}

struct scope *style_start(void) {
    style_prepare();
    struct sheet *own = css_sheet(browser_css, browser_css_end - browser_css, "", 1);
    return css_scope_of(&own, 1);
}

// 0 if they look the same, 1 if only colors are different, and 2 if things could change their place.
int style_differs(const struct style *a, const struct style *b) {
    struct style x = *a;
    if (!memcmp(a, b, sizeof x))
        return 0;
    x.color = b->color, x.text_fill = b->text_fill, x.caret = b->caret, x.accent = b->accent, x.background_color = b->background_color, x.outline_color = b->outline_color, x.line_color = b->line_color;
    memcpy(x.border_color, b->border_color, sizeof x.border_color);
    x.opacity = b->opacity, x.cursor = b->cursor, x.fill = b->fill, x.stroke = b->stroke, x.shadow = b->shadow, x.text_shadow = b->text_shadow;
    x.underlines = b->underlines, x.line = b->line, x.line_more = b->line_more, x.line_style = b->line_style, x.variables = b->variables;
    x.visibility = b->visibility, x.outline_style = b->outline_style, x.outline_width = b->outline_width, x.outline_offset = b->outline_offset;
    x.back.images = b->back.images, x.back.image_count = b->back.image_count, x.back.positions = b->back.positions, x.back.sizes = b->back.sizes, x.back.repeats = b->back.repeats;
    x.back.clips = b->back.clips, x.back.origins = b->back.origins, x.back.attachments = b->back.attachments, x.column_rule_color = b->column_rule_color;
    x.stop_color = b->stop_color, x.line_size = b->line_size, x.line_offset = b->line_offset, x.filters = b->filters, x.list_image = b->list_image;
    return memcmp(&x, b, sizeof x) ? 2 : 1;
}

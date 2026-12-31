// Colors: their names, the functions that make them, and mixing them. There are many ways to say one in numbers, and each is a
// "space" here. To get from one to another, a color is turned into how much light of three kinds an eye gets from it (XYZ).
#include "style.h"

enum { SRGB, SRGB_LINEAR, P3, P3_LINEAR, A98, PROPHOTO, REC2020, XYZ_50, XYZ_65, LAB, LCH, OKLAB, OKLCH, HSL, HWB, SPACES };  // LCH comes right after LAB
enum { SHORTER, LONGER, INCREASING, DECREASING };  // which way around the color wheel
enum { NO_ALPHA = 8 };           // in `missing`, next to a bit for each number
static const char letters[SPACES][4] = { "rgb", "rgb", "rgb", "rgb", "rgb", "rgb", "rgb", "xyz", "xyz", "lab", "lch", "lab", "lch", "hsl", "hwb" };
static const char meanings[SPACES][4] = { "rgb", "rgb", "rgb", "rgb", "rgb", "rgb", "rgb", "rgb", "rgb", "Lab", "LCH", "Lab", "LCH", "HCL", "Hwk" };

static const char color_names[] =
    "aliceblue f0f8ff antiquewhite faebd7 aqua 00ffff aquamarine 7fffd4 azure f0ffff beige f5f5dc bisque ffe4c4 black 000000 "
    "blanchedalmond ffebcd blue 0000ff blueviolet 8a2be2 brown a52a2a burlywood deb887 cadetblue 5f9ea0 chartreuse 7fff00 "
    "chocolate d2691e coral ff7f50 cornflowerblue 6495ed cornsilk fff8dc crimson dc143c cyan 00ffff darkblue 00008b "
    "darkcyan 008b8b darkgoldenrod b8860b darkgray a9a9a9 darkgreen 006400 darkgrey a9a9a9 darkkhaki bdb76b darkmagenta 8b008b "
    "darkolivegreen 556b2f darkorange ff8c00 darkorchid 9932cc darkred 8b0000 darksalmon e9967a darkseagreen 8fbc8f "
    "darkslateblue 483d8b darkslategray 2f4f4f darkslategrey 2f4f4f darkturquoise 00ced1 darkviolet 9400d3 deeppink ff1493 "
    "deepskyblue 00bfff dimgray 696969 dimgrey 696969 dodgerblue 1e90ff firebrick b22222 floralwhite fffaf0 forestgreen 228b22 "
    "fuchsia ff00ff gainsboro dcdcdc ghostwhite f8f8ff gold ffd700 goldenrod daa520 gray 808080 green 008000 greenyellow adff2f "
    "grey 808080 honeydew f0fff0 hotpink ff69b4 indianred cd5c5c indigo 4b0082 ivory fffff0 khaki f0e68c lavender e6e6fa "
    "lavenderblush fff0f5 lawngreen 7cfc00 lemonchiffon fffacd lightblue add8e6 lightcoral f08080 lightcyan e0ffff "
    "lightgoldenrodyellow fafad2 lightgray d3d3d3 lightgreen 90ee90 lightgrey d3d3d3 lightpink ffb6c1 lightsalmon ffa07a "
    "lightseagreen 20b2aa lightskyblue 87cefa lightslategray 778899 lightslategrey 778899 lightsteelblue b0c4de lightyellow ffffe0 "
    "lime 00ff00 limegreen 32cd32 linen faf0e6 magenta ff00ff maroon 800000 mediumaquamarine 66cdaa mediumblue 0000cd "
    "mediumorchid ba55d3 mediumpurple 9370db mediumseagreen 3cb371 mediumslateblue 7b68ee mediumspringgreen 00fa9a "
    "mediumturquoise 48d1cc mediumvioletred c71585 midnightblue 191970 mintcream f5fffa mistyrose ffe4e1 moccasin ffe4b5 "
    "navajowhite ffdead navy 000080 oldlace fdf5e6 olive 808000 olivedrab 6b8e23 orange ffa500 orangered ff4500 orchid da70d6 "
    "palegoldenrod eee8aa palegreen 98fb98 paleturquoise afeeee palevioletred db7093 papayawhip ffefd5 peachpuff ffdab9 peru cd853f "
    "pink ffc0cb plum dda0dd powderblue b0e0e6 purple 800080 rebeccapurple 663399 red ff0000 rosybrown bc8f8f royalblue 4169e1 "
    "saddlebrown 8b4513 salmon fa8072 sandybrown f4a460 seagreen 2e8b57 seashell fff5ee sienna a0522d silver c0c0c0 skyblue 87ceeb "
    "slateblue 6a5acd slategray 708090 slategrey 708090 snow fffafa springgreen 00ff7f steelblue 4682b4 tan d2b48c teal 008080 "
    "thistle d8bfd8 tomato ff6347 turquoise 40e0d0 violet ee82ee wheat f5deb3 white ffffff whitesmoke f5f5f5 yellow ffff00 "
    "yellowgreen 9acd32 ";
static struct { word name; uint32_t color; } colors[160];
static int color_count;
static word first_color;         // the lowest one. A page can have used some of these words before

typedef double matrix[3][3];
static const matrix to_cones = { { 0.8190224379967030, 0.3619062600528904, -0.1288737815209879 }, { 0.0329836539323885, 0.9292868615863434, 0.0361446663506424 },
                                 { 0.0481771893596242, 0.2642395317527308, 0.6335478284694309 } };
static const matrix to_oklab = { { 0.2104542683093140, 0.7936177747023054, -0.0040720430116193 }, { 1.9779985324311684, -2.4285922420485799, 0.4505937096174110 },
                                 { 0.0259040424655478, 0.7827717124575296, -0.8086757549230774 } };
static const matrix to_65 = { { 0.955473421488075, -0.02309845494876471, 0.06325924320057072 }, { -0.0283697093338637, 1.0099953980813041, 0.021041441191917323 },
                              { 0.012314014864481998, -0.020507649298898964, 1.330365926242124 } };  // from the white of paper to the white of a screen
static matrix from_cones, from_oklab, from_65, to_light[REC2020 + 1], from_light[REC2020 + 1];

static void turn_back(const matrix m, matrix back) {
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            back[k][i] = m[(i + 1) % 3][(k + 1) % 3] * m[(i + 2) % 3][(k + 2) % 3] - m[(i + 1) % 3][(k + 2) % 3] * m[(i + 2) % 3][(k + 1) % 3];
    const double whole = m[0][0] * back[0][0] + m[0][1] * back[1][0] + m[0][2] * back[2][0];
    for (int i = 0; i < 9; i++)
        back[i / 3][i % 3] /= whole;
}

static void turn(const matrix m, const float in[3], float out[3]) {
    const double x = in[0], y = in[1], z = in[2];
    for (int i = 0; i < 3; i++)
        out[i] = m[i][0] * x + m[i][1] * y + m[i][2] * z;
}

// A screen makes its colors out of three lights. All of them together are white.
static void make_space(int space, double rx, double ry, double gx, double gy, double bx, double by, double wx, double wy) {
    const double at[4][2] = { { rx, ry }, { gx, gy }, { bx, by }, { wx, wy } };
    matrix back;
    float white[3], power[3];
    for (int i = 0; i < 3; i++)
        to_light[space][0][i] = at[i][0] / at[i][1], to_light[space][1][i] = 1, to_light[space][2][i] = (1 - at[i][0] - at[i][1]) / at[i][1];
    white[0] = wx / wy, white[1] = 1, white[2] = (1 - wx - wy) / wy;
    turn_back(to_light[space], back);
    turn(back, white, power);
    for (int i = 0; i < 9; i++)
        to_light[space][i / 3][i % 3] *= power[i % 3];
    turn_back(to_light[space], from_light[space]);
}

void colors_start(void) {
    for (int i = SRGB; i <= SRGB_LINEAR; i++)
        make_space(i, 0.64, 0.33, 0.30, 0.60, 0.15, 0.06, 0.3127, 0.3290);
    for (int i = P3; i <= P3_LINEAR; i++)
        make_space(i, 0.68, 0.32, 0.265, 0.69, 0.15, 0.06, 0.3127, 0.3290);
    make_space(A98, 0.64, 0.33, 0.21, 0.71, 0.15, 0.06, 0.3127, 0.3290);
    make_space(PROPHOTO, 0.734699, 0.265301, 0.159597, 0.840403, 0.036598, 0.000105, 0.3457, 0.3585);
    make_space(REC2020, 0.708, 0.292, 0.170, 0.797, 0.131, 0.046, 0.3127, 0.3290);
    turn_back(to_cones, from_cones);
    turn_back(to_oklab, from_oklab);
    turn_back(to_65, from_65);
    color_count = 0;
    first_color = 0xffffffff;
    for (const char *at = color_names; *at; at += 7) {
        const char *end = strchr(at, ' ');
        const word name = colors[color_count].name = word_of(at, end - at);
        first_color = name < first_color ? name : first_color;
        at = end + 1;
        colors[color_count++].color = 0xff000000 | strtoul(at, NULL, 16);
    }
}

static int color_of(word name, const struct context *c, uint32_t *color) {
    const int dark = c->style && c->style->dark;
    switch (name) {
    case W_transparent:
        *color = 0;
        return 1;
    case W_currentcolor:
        *color = CURRENT;
        return 1;
    case W_canvas: case W_field: case W_window: case W_menu: case W_infobackground: case W_activecaption: case W_appworkspace: case W_background:
    case W_inactivecaption: case W_scrollbar:
        *color = dark ? 0xff121212 : 0xffffffff;
        return 1;
    case W_canvastext: case W_fieldtext: case W_buttontext: case W_windowtext: case W_menutext: case W_infotext: case W_marktext: case W_captiontext:
    case W_buttonborder: case W_activeborder: case W_inactiveborder: case W_threeddarkshadow: case W_threedlightshadow: case W_threedshadow: case W_windowframe:
        *color = dark ? 0xffffffff : 0xff000000;
        return 1;
    case W_linktext: case W__webkit_link:
        *color = dark ? 0xff9e9eff : 0xff0000ee;
        return 1;
    case W_visitedtext:
        *color = dark ? 0xffd0adf0 : 0xff551a8b;
        return 1;
    case W_activetext:
        *color = 0xffff0000;
        return 1;
    case W_buttonface: case W_threedface: case W_threedhighlight: case W_buttonhighlight: case W_buttonshadow:
        *color = dark ? 0xff6b6b6b : 0xffefefef;
        return 1;
    case W_graytext: case W_inactivecaptiontext:
        *color = 0xff808080;
        return 1;
    case W_highlight:
        *color = 0xcc0041c6;
        return 1;
    case W_selecteditem:
        *color = 0xff1967d2;
        return 1;
    case W_accentcolor:
        *color = 0xff0075ff;
        return 1;
    case W_highlighttext: case W_selecteditemtext: case W_accentcolortext:
        *color = 0xffffffff;
        return 1;
    case W_mark:
        *color = 0xffffff00;
        return 1;
    }
    if (name < first_color)
        return 0;
    for (int i = 0; i < color_count; i++)
        if (colors[i].name == name) {
            *color = colors[i].color;
            return 1;
        }
    return 0;
}

// The numbers for a screen don't grow like the light does, because eyes see small differences better in the dark.
static float light_of(int space, float number) {
    const float a = fabsf(number);
    switch (space) {
    case SRGB: case P3:
        return copysignf(a <= 0.04045f ? a / 12.92f : powf((a + 0.055f) / 1.055f, 2.4f), number);
    case A98:
        return copysignf(powf(a, 563 / 256.0f), number);
    case PROPHOTO:
        return copysignf(a <= 16 / 512.0f ? a / 16 : powf(a, 1.8f), number);
    case REC2020:
        return copysignf(a < 0.08124286f ? a / 4.5f : powf((a + 0.09929683f) / 1.09929683f, 1 / 0.45f), number);
    default:
        return number;
    }
}

static float number_of(int space, float light) {
    const float a = fabsf(light);
    switch (space) {
    case SRGB: case P3:
        return copysignf(a <= 0.0031308f ? 12.92f * a : 1.055f * powf(a, 1 / 2.4f) - 0.055f, light);
    case A98:
        return copysignf(powf(a, 256 / 563.0f), light);
    case PROPHOTO:
        return copysignf(a < 1 / 512.0f ? a * 16 : powf(a, 1 / 1.8f), light);
    case REC2020:
        return copysignf(a < 0.01805397f ? a * 4.5f : 1.09929683f * powf(a, 0.45f) - 0.09929683f, light);
    default:
        return light;
    }
}

static void from_wheel(float hue, float saturation, float lightness, float rgb[3]) {
    static const float start[3] = { 0, 8, 4 };
    hue = fmodf(hue, 360);
    hue += hue < 0 ? 360 : 0;
    const float a = saturation * min2(lightness, 1 - lightness);
    for (int i = 0; i < 3; i++) {
        const float k = fmodf(start[i] + hue / 30, 12);
        rgb[i] = lightness - a * max2(-1, min2(min2(k - 3, 9 - k), 1));
    }
}

static float hue_from(const float rgb[3], float most, float wide) {
    const float r = rgb[0], g = rgb[1], b = rgb[2];
    return !wide ? 0 : 60 * (most == r ? (g - b) / wide + (g < b ? 6 : 0) : most == g ? (b - r) / wide + 2 : (r - g) / wide + 4);
}

static void to_xyz(int space, const float p[3], float xyz[3]) {
    float q[3];
    switch (space) {
    case XYZ_65:
        memcpy(xyz, p, sizeof q);
        return;
    case XYZ_50:
        turn(to_65, p, xyz);
        return;
    case LAB: {
        static const float white[3] = { 0.9642956764f, 1, 0.8251046025f };
        const float y = (p[0] + 16) / 116, at[3] = { y + p[1] / 500, y, y - p[2] / 200 };
        for (int i = 0; i < 3; i++)
            q[i] = white[i] * (at[i] > 6 / 29.0f ? at[i] * at[i] * at[i] : (116 * at[i] - 16) * 27 / 24389);
        to_xyz(XYZ_50, q, xyz);
        return;
    }
    case OKLAB:
        turn(from_oklab, p, q);
        for (int i = 0; i < 3; i++)
            q[i] = q[i] * q[i] * q[i];
        turn(from_cones, q, xyz);
        return;
    case LCH: case OKLCH:
        q[0] = p[0], q[1] = p[1] * cosf(p[2] * (float)M_PI / 180), q[2] = p[1] * sinf(p[2] * (float)M_PI / 180);
        to_xyz(space - 1, q, xyz);
        return;
    case HSL:
        from_wheel(p[0], p[1] / 100, p[2] / 100, q);
        to_xyz(SRGB, q, xyz);
        return;
    case HWB: {
        const float sum = p[1] + p[2];
        from_wheel(p[0], 1, 0.5f, q);
        for (int i = 0; i < 3; i++)
            q[i] = sum >= 100 ? p[1] / sum : q[i] * (1 - sum / 100) + p[1] / 100;
        to_xyz(SRGB, q, xyz);
        return;
    }
    default:
        for (int i = 0; i < 3; i++)
            q[i] = light_of(space, p[i]);
        turn(to_light[space], q, xyz);
        if (space == PROPHOTO)
            memcpy(q, xyz, sizeof q), turn(to_65, q, xyz);
    }
}

static void from_xyz(int space, const float xyz[3], float p[3]) {
    float q[3];
    switch (space) {
    case XYZ_65:
        memcpy(p, xyz, sizeof q);
        return;
    case XYZ_50:
        turn(from_65, xyz, p);
        return;
    case LAB:
        turn(from_65, xyz, q);
        q[0] /= 0.9642956764f, q[2] /= 0.8251046025f;
        for (int i = 0; i < 3; i++)
            q[i] = q[i] > 216 / 24389.0f ? cbrtf(q[i]) : (24389 / 27.0f * q[i] + 16) / 116;
        p[0] = 116 * q[1] - 16, p[1] = 500 * (q[0] - q[1]), p[2] = 200 * (q[1] - q[2]);
        return;
    case OKLAB:
        turn(to_cones, xyz, q);
        for (int i = 0; i < 3; i++)
            q[i] = cbrtf(q[i]);
        turn(to_oklab, q, p);
        return;
    case LCH: case OKLCH:
        from_xyz(space - 1, xyz, q);
        p[0] = q[0], p[1] = hypotf(q[1], q[2]), p[2] = atan2f(q[2], q[1]) * 180 / (float)M_PI;
        p[2] += p[2] < 0 ? 360 : 0;
        return;
    case HSL: case HWB: {
        from_xyz(SRGB, xyz, q);
        const float most = max2(q[0], max2(q[1], q[2])), least = min2(q[0], min2(q[1], q[2])), middle = (most + least) / 2;
        const float strong = most == least || middle == 0 || middle == 1 ? 0 : (most - middle) / min2(middle, 1 - middle);
        p[0] = hue_from(q, most, most - least);
        p[1] = 100 * (space == HWB ? least : fabsf(strong)), p[2] = 100 * (space == HWB ? 1 - most : middle);
        if (space == HSL && strong < 0)
            p[0] = fmodf(p[0] + 180, 360);
        return;
    }
    default:
        memcpy(q, xyz, sizeof q);
        if (space == PROPHOTO)
            turn(from_65, xyz, q);
        turn(from_light[space], q, p);
        for (int i = 0; i < 3; i++)
            p[i] = number_of(space, p[i]);
    }
}

static int hue_in(int space) { return space == HSL || space == HWB ? 0 : space == LCH || space == OKLCH ? 2 : -1; }

static struct tint tint_in(struct tint t, int space) {
    struct tint new = { .space = space, .alpha = t.alpha, .missing = t.missing & NO_ALPHA };
    const int hue = hue_in(space);
    float xyz[3];
    if (t.space == space)
        return t;
    to_xyz(t.space, t.p, xyz);
    from_xyz(space, xyz, new.p);
    for (int i = 0; i < 9; i++)  // a number that's missing is also missing where the same thing is said
        if (t.missing & 1 << i / 3 && meanings[t.space][i / 3] == meanings[space][i % 3])
            new.missing |= 1 << i % 3, new.p[i % 3] = 0;
    if (hue >= 0 && (space == HWB ? 100 - new.p[1] - new.p[2] : new.p[1]) < (space == OKLCH ? 1e-5f : space == LCH ? 0.0015f : 0.01f))
        new.missing |= 1 << hue, new.p[hue] = 0;  // gray isn't anywhere on the color wheel
    return new;
}

static uint32_t byte_of(float number) {
    return number >= 1 ? 255 : number > 0 ? number * 255 + 0.5f : 0;
}

uint32_t color_of_tint(struct tint t) {
    t = tint_in(t, SRGB);
    return byte_of(t.alpha) << 24 | byte_of(t.p[0]) << 16 | byte_of(t.p[1]) << 8 | byte_of(t.p[2]);
}

struct tint mix_tints(struct tint a, struct tint b, float part, struct mixing how) {
    const int hue = hue_in(how.space);
    a = tint_in(a, how.space), b = tint_in(b, how.space);
    struct tint all = { .space = how.space, .missing = a.missing & b.missing };
    for (int i = 0; i < 3; i++) {
        a.p[i] = a.missing & 1 << i ? b.p[i] : a.p[i];
        b.p[i] = b.missing & 1 << i ? a.p[i] : b.p[i];
    }
    a.alpha = a.missing & NO_ALPHA ? b.alpha : a.alpha;
    b.alpha = b.missing & NO_ALPHA ? a.alpha : b.alpha;
    all.alpha = a.alpha + (b.alpha - a.alpha) * part;
    for (int i = 0; i < 3; i++) {
        if (i != hue) {
            all.p[i] = all.alpha > 0 ? (a.p[i] * a.alpha * (1 - part) + b.p[i] * b.alpha * part) / all.alpha : 0;
            continue;
        }
        float way = fmodf(b.p[i], 360) - fmodf(a.p[i], 360);
        way += how.way == SHORTER ? way > 180 ? -360 : way < -180 ? 360 : 0 : how.way == INCREASING ? way < 0 ? 360 : 0 : how.way == DECREASING ? way > 0 ? -360 : 0
               : way > 0 && way < 180 ? -360 : way > -180 && way <= 0 ? 360 : 0;
        all.p[i] = a.p[i] + way * part;
    }
    return all;
}

struct mixing usual_mixing(int is_old) { return (struct mixing){ is_old ? SRGB : OKLAB, SHORTER }; }

static int space_named(word name) {
    static const struct { word name; int space; } spaces[] = {
        { W_srgb, SRGB }, { W_srgb_linear, SRGB_LINEAR }, { W_display_p3, P3 }, { W_display_p3_linear, P3_LINEAR }, { W_a98_rgb, A98 }, { W_prophoto_rgb, PROPHOTO },
        { W_rec2020, REC2020 }, { W_xyz, XYZ_65 }, { W_xyz_d65, XYZ_65 }, { W_xyz_d50, XYZ_50 }, { W_lab, LAB }, { W_lch, LCH }, { W_oklab, OKLAB },
        { W_oklch, OKLCH }, { W_hsl, HSL }, { W_hwb, HWB }
    };
    for (size_t i = 0; i < sizeof spaces / sizeof *spaces; i++)
        if (spaces[i].name == name)
            return spaces[i].space;
    return -1;
}

// Like "in oklch longer hue".
int read_mixing(struct tokens *t, struct mixing *how) {
    static const word ways[] = { W_shorter, W_longer, W_increasing, W_decreasing, 0 };
    word way = 0;
    if (t->at + 1 >= t->end || t->at->kind != NAME || t->at->name != W_in || t->at[1].kind != NAME)
        return 0;
    how->space = space_named(t->at[1].name);
    how->way = SHORTER;
    t->at += 2;
    if (read_word(t, ways, &way)) {
        how->way = way == W_shorter ? SHORTER : way == W_longer ? LONGER : way == W_increasing ? INCREASING : DECREASING;
        if (hue_in(how->space) < 0 || t->at >= t->end || t->at->name != W_hue)
            return 0;
        t->at++;
    }
    return how->space >= 0;
}

enum { NOTHING_THERE, A_NUMBER, A_PART, MISSING_ };
static int read_one(struct tokens *in, const struct context *c, float whole, int is_hue, float *number) {
    const struct token *a = in->at;
    if (a >= in->end)
        return NOTHING_THERE;
    if (a->kind == NAME && a->name == W_none) {
        in->at++;
        *number = 0;
        return MISSING_;
    }
    if (a->kind == PERCENT && !is_hue) {
        *number = in->at++->number / 100 * whole;
        return A_PART;
    }
    if (a->kind == SIZED && is_hue) {
        if (!read_angle(in, c, number))
            return NOTHING_THERE;
        *number *= 180 / (float)M_PI;
        return A_NUMBER;
    }
    return read_math(in, c, whole, number);
}

// The numbers in a color function, like "120 50% 50% / 0.5". The old functions can also have commas between them, but then they're strict.
static int read_parts(struct tokens *in, const struct context *c, const float whole[3], int can_have_commas, struct tint *t) {
    int commas = 0, kinds[3];
    const int hue = hue_in(t->space);
    for (int i = 0; i < 3; i++) {
        const int has_comma = i && read_mark(in, ',');
        commas = i == 1 ? has_comma : commas;
        kinds[i] = read_one(in, c, whole[i], i == hue, &t->p[i]);
        if (!kinds[i] || (i == 2 && has_comma != commas))
            return 0;
        t->missing |= (kinds[i] == MISSING_) << i;
    }
    if (commas && (!can_have_commas || t->missing || kinds[1] != kinds[2] || (hue ? kinds[0] != kinds[1] : kinds[1] != A_PART)))
        return 0;
    if (in->at < in->end) {
        const int kind = read_mark(in, commas ? ',' : '/') ? read_one(in, c, 1, 0, &t->alpha) : NOTHING_THERE;
        if (!kind || (commas && kind == MISSING_))
            return 0;
        t->missing |= kind == MISSING_ ? NO_ALPHA : 0;
        t->alpha = max2(0, min2(t->alpha, 1));
    }
    return in->at >= in->end;
}

static int read_mix(struct tokens *in, const struct context *c, struct tint *mixed) {
    struct mixing how = { OKLAB, SHORTER };
    struct { struct tint tint; float part; } all[8];
    int count = 0, open = 0;
    float sum = 0, done = 0;
    if (in->at < in->end && in->at->kind == NAME && in->at->name == W_in && !(read_mixing(in, &how) && read_mark(in, ',')))
        return 0;
    for (; in->at < in->end && count < 8; count++) {
        all[count].part = -1;
        if (count && !read_mark(in, ','))
            return 0;
        for (int side = 0; side < 2; side++) {
            float part;
            struct tokens before = *in;
            if (all[count].part < 0 && read_one(in, c, 1, 0, &part) == A_PART)
                all[count].part = part;
            else
                *in = before;
            if (!side && !read_tint(in, c, &all[count].tint))
                return 0;
        }
        if (all[count].part > 1)
            return 0;
        open += all[count].part < 0;
        sum += max2(all[count].part, 0);
    }
    const float rest = open ? max2(1 - sum, 0) / open : 0;
    sum = open ? max2(sum, 1) : sum;
    if (count < 2 || in->at < in->end)
        return 0;
    for (int i = 0; i < count; i++) {
        const float part = all[i].part < 0 ? rest : all[i].part;
        done += part;
        *mixed = i ? mix_tints(*mixed, all[i].tint, done ? part / done : 0, how) : tint_in(all[i].tint, how.space);
    }
    mixed->alpha *= min2(sum, 1);
    return 1;
}

static int read_color_function(struct tokens *t, const struct context *c, struct tint *tint) {
    static const struct { word name; int space, has_commas; float whole[3]; } functions[] = {
        { W_rgb, SRGB, 1, { 255, 255, 255 } }, { W_rgba, SRGB, 1, { 255, 255, 255 } }, { W_hsl, HSL, 1, { 0, 100, 100 } }, { W_hsla, HSL, 1, { 0, 100, 100 } },
        { W_hwb, HWB, 0, { 0, 100, 100 } }, { W_lab, LAB, 0, { 100, 125, 125 } }, { W_lch, LCH, 0, { 100, 150, 0 } }, { W_oklab, OKLAB, 0, { 1, 0.4f, 0.4f } },
        { W_oklch, OKLCH, 0, { 1, 0.4f, 0 } }, { W_color, -1, 0, { 1, 1, 1 } }, { 0 }
    };
    const word name = t->at->name;
    struct tokens in = enter_function(t);
    struct tint from;
    int is_new = 1, i = 0, good;
    if (name == W_color_mix)
        return read_mix(&in, c, tint);
    if (name == W_light_dark) {
        struct tokens light = css_split(&in, ',');
        return read_tint(c->style && c->style->dark ? &in : &light, c, tint);
    }
    if (name == W_contrast_color) {
        if (!read_tint(&in, c, &from) || in.at < in.end)
            return 0;
        const float light = max2(tint_in(from, XYZ_65).p[1], 0) + 0.05f;
        *tint = (struct tint){ .space = SRGB, .alpha = 1, .is_old = 1 };
        tint->p[0] = tint->p[1] = tint->p[2] = 1.05f / light >= light / 0.05f;
        return 1;
    }
    while (functions[i].name && functions[i].name != name)
        i++;
    if (!functions[i].name)
        return 0;
    if (in.at < in.end && in.at->kind == NAME && in.at->name == W_from) {  // "rgb(from red r g b)" makes a color out of another one
        in.at++;
        is_new = 0;
        if (!read_tint(&in, c, &from))
            return 0;
    }
    const int space = name == W_color ? in.at < in.end ? space_named(in.at++->name) : -1 : functions[i].space;
    const float more = space == SRGB && name != W_color ? 255 : 1;
    if (space < 0 || (name == W_color && space >= LAB))
        return 0;
    *tint = (struct tint){ .space = space, .alpha = 1 };
    if (!is_new) {
        from = tint_in(from, space);
        for (int k = 0; k < 3; k++)
            known_numbers[k].name = word_of(&letters[space][k], 1), known_numbers[k].number = from.p[k] * more;
        known_numbers[3].name = W_alpha, known_numbers[3].number = tint->alpha = from.alpha;
        known_count = 4;
    }
    good = read_parts(&in, c, functions[i].whole, functions[i].has_commas && is_new, tint);
    known_count = 0;
    for (int k = 0; k < 3; k++)
        tint->p[k] /= more;
    if (is_new && (more > 1 || space == HSL))
        for (int k = space == HSL; k < 3; k++)
            tint->p[k] = max2(0, min2(tint->p[k], space == HSL ? 100 : 1));
    if (space >= LAB && space <= OKLCH)
        tint->p[0] = max2(0, min2(tint->p[0], space <= LCH ? 100 : 1));
    if (space == LCH || space == OKLCH)
        tint->p[1] = max2(0, tint->p[1]);
    tint->is_old = is_new && (more > 1 || space >= HSL);
    return good;
}

static int read_hex(const struct token *a, uint32_t *color) {
    uint32_t digits[8];
    const uint32_t count = a->length;
    if (count != 3 && count != 4 && count != 6 && count != 8)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        const char d = a->text[i] | 32;
        if (!is_digit(a->text[i]) && !(d >= 'a' && d <= 'f'))
            return 0;
        digits[i] = is_digit(a->text[i]) ? a->text[i] - '0' : d - 'a' + 10;
    }
    uint32_t p[4] = { 0, 0, 0, 255 };
    for (uint32_t i = 0; i < (count < 6 ? count : count / 2); i++)
        p[i] = count < 6 ? digits[i] * 17 : digits[2 * i] * 16 + digits[2 * i + 1];
    *color = p[3] << 24 | p[0] << 16 | p[1] << 8 | p[2];
    return 1;
}

int read_tint(struct tokens *t, const struct context *c, struct tint *tint) {
    uint32_t color;
    const struct token *start = t->at;
    if (start >= t->end)
        return 0;
    if ((start->kind == HASH && read_hex(start, &color)) || (start->kind == NAME && color_of(start->name, c, &color))) {
        color = color != CURRENT ? color : c->style ? c->style->color : 0xff000000;
        *tint = (struct tint){ .space = SRGB, .alpha = (color >> 24) / 255.0f, .is_old = 1 };
        for (int i = 0; i < 3; i++)
            tint->p[i] = (color >> (16 - 8 * i) & 255) / 255.0f;
        t->at++;
        return 1;
    }
    if (start->kind == FUNCTION && read_color_function(t, c, tint))
        return 1;
    t->at = start;
    return 0;
}

float brightness_of(uint32_t color) {  // from 0 to 1, the way that people see it
    static const float parts[] = { 0.0722f, 0.7152f, 0.2126f };
    float all = 0;
    for (int i = 0; i < 3; i++)
        all += parts[i] * light_of(SRGB, (color >> 8 * i & 255) / 255.0f);
    return all;
}

int read_color(struct tokens *t, const struct context *c, uint32_t *color) {
    struct tint tint;
    if (t->at < t->end && t->at->kind == NAME && t->at->name == W_currentcolor) {
        t->at++;
        *color = CURRENT;
        return 1;
    }
    if (!read_tint(t, c, &tint))
        return 0;
    *color = color_of_tint(tint);
    return 1;
}

// What scripts can do with fonts: see those of the page, wait for them, and bring their own. faces.c chooses between them.
#include "script.h"

static JSValue number_of(JSContext *ctx, const struct face *face) { return JS_NewInt64(ctx, (intptr_t)face); }

static const struct face *face_with(JSContext *ctx, JSValueConst number) {  // scripts only know that, so a wrong one is nobody
    int64_t value = 0;
    JS_ToInt64(ctx, &value, number);
    const struct face *face = (const struct face *)(intptr_t)value;
    return face_is_known(face) ? face : NULL;
}

FUNCTION(get_faces) {            // those of the page's style sheets: for each one its number and what it's doing
    (void)this, (void)argc, (void)argv;
    int count;
    const struct face *const *list = css_faces(NULL, &count);
    const JSValue all = JS_NewArray(ctx);
    for (int i = 0; i < count; i++) {
        JS_DefinePropertyValueUint32(ctx, all, 2 * i, number_of(ctx, list[i]), JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, all, 2 * i + 1, JS_NewInt32(ctx, face_state(list[i], 0)), JS_PROP_C_W_E);
    }
    return all;
}

FUNCTION(get_face) {             // what one is doing, and whether it's needed now
    (void)this, (void)argc;
    const struct face *face = face_with(ctx, argv[0]);
    return JS_NewInt32(ctx, face ? face_state(face, JS_ToBool(ctx, argv[1])) : FACE_LOST);
}

FUNCTION(get_face_value) {       // what the page says about it, like for "font-weight". Nothing if it doesn't
    (void)this, (void)argc;
    const struct face *face = face_with(ctx, argv[0]);
    const char *name = JS_ToCString(ctx, argv[1]);
    chars text = { 0 };
    for (struct tokens rest = face && name ? face->all : (struct tokens){ 0 }; rest.at < rest.end;) {
        const struct tokens one = css_split(&rest, ';');
        if (one.at + 2 >= one.end || one.at->kind != NAME || strcmp(word_text(one.at->name), name))
            continue;
        text.count = 0;
        write_tokens((struct tokens){ one.at + 2, one.end }, one.at->name, &text);
    }
    for (int i = 0; name && !strcmp(name, "unicode-range") && face && i < face->range_count; i++) {
        char range[40];
        const uint32_t from = face->ranges[i][0], to = face->ranges[i][1];
        text.count = i ? text.count : 0;
        for (const char *c = (snprintf(range, sizeof range, from == to ? "%sU+%X" : "%sU+%X-%X", i ? ", " : "", from, to), range); *c; c++)
            ADD(&text) = *c;
    }
    JS_FreeCString(ctx, name);
    const JSValue value = text.count ? new_text(ctx, text.items, text.count) : JS_UNDEFINED;
    free(text.items);
    return value;
}

FUNCTION(make_face) {            // from a rule like @font-face. Its number, or 0 if that makes no sense
    (void)this, (void)argc;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    const struct face *face = text ? face_make(text, length) : NULL;
    JS_FreeCString(ctx, text);
    return number_of(ctx, face);
}

FUNCTION(use_face) {             // whether the page has it
    (void)this, (void)argc;
    face_use(face_with(ctx, argv[0]), JS_ToBool(ctx, argv[1]));
    return JS_UNDEFINED;
}

FUNCTION(get_faces_for) {        // the numbers of those that a text in a font like "bold 12px Arial" needs. Nothing if that isn't a font
    (void)this, (void)argc;
    size_t font_length, length;
    const char *font = JS_ToCStringLen(ctx, &font_length, argv[0]), *text = JS_ToCStringLen(ctx, &length, argv[1]);
    const struct face *needed[256];
    struct style style;
    int count = -1;
    page_settle();
    if (font && text)
        FOR_A_MOMENT(font, font_length, {
            if (style_with_font(css_tokens(now_read, font_length), &style))
                count = fonts_need(style.fonts, text, length, needed, 256);
        });
    const JSValue all = count < 0 ? JS_UNDEFINED : JS_NewArray(ctx);
    for (int i = 0; i < count; i++)
        JS_DefinePropertyValueUint32(ctx, all, i, number_of(ctx, needed[i]), JS_PROP_C_W_E);
    JS_FreeCString(ctx, font);
    JS_FreeCString(ctx, text);
    return all;
}

FUNCTION(get_font_news) {
    (void)this, (void)argc, (void)argv;
    page_settle();
    return JS_NewUint32(ctx, fonts_news);
}

const struct functions font_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("faces", 0, get_faces), JS_CFUNC_DEF("face", 2, get_face), JS_CFUNC_DEF("faceValue", 2, get_face_value),
              JS_CFUNC_DEF("makeFace", 1, make_face), JS_CFUNC_DEF("useFace", 2, use_face), JS_CFUNC_DEF("facesFor", 2, get_faces_for),
              JS_CFUNC_DEF("fontNews", 0, get_font_news)),
    { 0 }
};

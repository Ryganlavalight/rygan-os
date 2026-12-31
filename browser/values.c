// What scripts read and write in the fields of a page: texts, what's checked or chosen, and where the cursor is.
#include "script.h"

#define FIELD_OF(n) (void)this, (void)argc; struct node *n = node_this(ctx, argv[0]); if (!n) return JS_EXCEPTION

// Scripts count letters like UTF-16 does: those outside of the first 65536 are two.
static size_t units_of(const char *text, size_t bytes) {
    size_t units = 0;
    for (size_t i = 0; i < bytes; i++)
        units += ((text[i] & 0xc0) != 0x80) + ((text[i] & 0xf8) == 0xf0);
    return units;
}

static size_t bytes_of(const char *text, size_t length, double units) {
    size_t at = 0;
    for (double done = 0; at < length && done < units; done++) {
        done += (text[at] & 0xf8) == 0xf0;
        while (++at < length && (text[at] & 0xc0) == 0x80)
            ;
    }
    return at;
}

FUNCTION(get_field_text) {
    FIELD_OF(n);
    size_t length;
    const char *text = field_text(n, &length);
    return new_text(ctx, text, length);
}

FUNCTION(set_field_text) {
    FIELD_OF(n);
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[1]);
    if (!text)
        return JS_EXCEPTION;
    field_write(n, text, length);
    JS_FreeCString(ctx, text);
    news |= PAINT | (n->state & TEXT_MATTERS ? LOOKS : 0);
    return JS_UNDEFINED;
}

FUNCTION(is_checked) {           // or chosen, for an option. With a value, that changes it
    FIELD_OF(n);
    if (argc > 1)
        field_check(n, JS_ToBool(ctx, argv[1]));
    if (argc > 2)                // a new option: what the page says about it still counts
        n->state &= ~TOUCHED;
    news |= argc > 1 ? LOOKS : 0;
    return JS_NewBool(ctx, n->state & CHECKED);
}

FUNCTION(clear_option) {         // even if none is chosen then
    FIELD_OF(n);
    n->state &= ~CHECKED;
    news |= LOOKS;
    return JS_UNDEFINED;
}

FUNCTION(get_marked) {           // [start, end, whether the cursor is at the start]
    FIELD_OF(n);
    const struct edit *e = field_edit(n);
    const JSValue list = JS_NewArray(ctx);
    JS_DefinePropertyValueUint32(ctx, list, 0, JS_NewInt64(ctx, units_of(e->text, edit_from(e))), JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(ctx, list, 1, JS_NewInt64(ctx, units_of(e->text, edit_to(e))), JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(ctx, list, 2, JS_NewBool(ctx, e->cursor < e->mark), JS_PROP_C_W_E);
    return list;
}

FUNCTION(set_marked) {
    FIELD_OF(n);
    struct edit *e = field_edit(n);
    double from, to;
    if (JS_ToFloat64(ctx, &from, argv[1]) || JS_ToFloat64(ctx, &to, argv[2]))
        return JS_EXCEPTION;
    const size_t end = bytes_of(e->text, e->length, to), start = bytes_of(e->text, e->length, from < to ? from : to);
    const int is_back = JS_ToBool(ctx, argv[3]);
    edit_move(e, is_back ? end : start, 0);
    edit_move(e, is_back ? start : end, 1);
    news |= PAINT;
    return JS_UNDEFINED;
}

FUNCTION(get_form) {
    FIELD_OF(n);
    return object_of(ctx, form_of(n));
}

FUNCTION(is_field_off) {
    FIELD_OF(n);
    return JS_NewBool(ctx, field_is_off(n));
}

FUNCTION(reset_field) {
    FIELD_OF(n);
    field_reset(n);
    news |= LOOKS;
    return JS_UNDEFINED;
}

const struct functions value_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("text", 1, get_field_text), JS_CFUNC_DEF("setText", 2, set_field_text), JS_CFUNC_DEF("checked", 1, is_checked),
              JS_CFUNC_DEF("clear", 1, clear_option),
              JS_CFUNC_DEF("marked", 1, get_marked), JS_CFUNC_DEF("mark", 4, set_marked), JS_CFUNC_DEF("form", 1, get_form),
              JS_CFUNC_DEF("isOff", 1, is_field_off), JS_CFUNC_DEF("reset", 1, reset_field)),
    { 0 }
};

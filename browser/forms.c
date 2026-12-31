// Forms: what a website gets when someone sends one.
#include "paint.h"
#include <stdio.h>
#include <strings.h>

static LIST(char) data;
static char boundary[60];        // between the parts, or nothing if it's written like in an address
static int encoding;             // most websites want UTF-8

static void add(const char *text, size_t length) {
    if (data.count + length > data.room) {
        const size_t room = data.count + data.count / 2 + length + 1000;
        char *items = realloc(data.items, room);
        if (!items)
            page_failed("There isn't enough memory for what this page sends.");
        data.items = items;
        data.room = room;
    }
    memcpy(data.items + data.count, text, length);
    data.count += length;
}

static void add_text(const char *text) { add(text, strlen(text)); }

// Every line break is sent as two characters. In an address, a space is a +, and most other characters are numbers.
static void add_value(const char *text, size_t length) {
    for (const char *at = text, *end = text + length; at < end;) {
        char c = *at, code[20];
        if ((uint8_t)c >= 0x80 && encoding != UTF8) {
            const uint32_t letter = read_utf8(&at, end);
            const int byte = encoding_byte(encoding, letter);
            if (byte < 0) {          // there's no such letter, so its number has to do
                snprintf(code, sizeof code, "&#%u;", (unsigned)letter);
                add_value(code, strlen(code));
                continue;
            }
            c = byte;
        } else {
            at++;
        }
        if (c == '\n' || c == '\r') {
            at += c == '\r' && at < end && *at == '\n';
            add_text(*boundary ? "\r\n" : "%0D%0A");
        } else if (*boundary || is_letter(c) || is_digit(c) || (c && strchr("*-._", c))) {
            add(&c, 1);
        } else if (c == ' ') {
            add_text("+");
        } else {
            snprintf(code, sizeof code, "%%%02X", (uint8_t)c);
            add_text(code);
        }
    }
}

static void add_name(const char *name) {  // between two quotes
    for (; *name; name++)
        if (*name == '"' || *name == '\n' || *name == '\r')
            add_text(*name == '"' ? "%22" : *name == '\n' ? "%0A" : "%0D");
        else
            add(name, 1);
}

static void choose_encoding(const struct node *form) {
    const char *at = node_value(form, word_of("accept-charset", 14));
    for (encoding = -1; at && *at && encoding < 0; at += strcspn(at, " ,\n\t"), at += strspn(at, " ,\n\t"))
        encoding = encoding_named(at, strcspn(at, " ,\n\t"));
    encoding = encoding < 0 ? now.encoding : encoding;
    if (encoding == UTF16 || encoding == UTF16_BIG || encoding == NO_TEXT)
        encoding = UTF8;
}

static void start_part(const char *name) {
    add_text("--");
    add_text(boundary);
    add_text("\r\nContent-Disposition: form-data; name=\"");
    add_name(name);
}

static void add_field(const char *name, const char *value, size_t length) {
    if (!*boundary) {
        add_text(data.count ? "&" : "");
        add_value(name, strlen(name));
        add_text("=");
        add_value(value, length);
        return;
    }
    start_part(name);
    add_text("\"\r\n\r\n");
    add_value(value, length);
    add_text("\r\n");
}

static void add_file(const char *name, const struct upload *file) {  // or NULL, because a field without a file is sent, too
    const char *file_name = file ? file->name : "", *type = upload_type(file_name);
    if (!*boundary) {            // websites that want to have the file ask for the other way
        add_field(name, file_name, strlen(file_name));
        return;
    }
    start_part(name);
    add_text("\"; filename=\"");
    add_name(file_name);
    add_text("\"\r\nContent-Type: ");
    add_text(*type ? type : "application/octet-stream");
    add_text("\r\n\r\n");
    if (file)
        add((const char *)file->bytes, file->size);
    add_text("\r\n");
}

static const char *button_type(const struct node *n) {  // NULL if it isn't one
    const int kind = field_kind(n);
    const char *type = node_value(n, W_type);
    if (kind == BUTTON_FIELD)
        return type;
    if (node_is(n, W_button) && type && (!strcasecmp(type, "reset") || !strcasecmp(type, "button")))
        return type;
    if (node_is(n, W_button) && !(type && !strcasecmp(type, "submit")) && (node_has(n, word_of("commandfor", 10)) || node_has(n, word_of("command", 7))))
        return "button";
    return node_is(n, W_button) || kind == IMAGE_FIELD ? "submit" : NULL;
}

int is_submit(const struct node *n) { return button_type(n) && !strcasecmp(button_type(n), "submit"); }
int is_reset(const struct node *n) { return button_type(n) && !strcasecmp(button_type(n), "reset"); }

struct node *form_of(const struct node *field) {
    const char *name = node_value(field, W_form);
    if (name) {
        struct node *form = node_by_id(field, name, strlen(name));
        return form && node_is(form, W_form) ? form : NULL;
    }
    for (struct node *n = field->parent; n && n->kind != FRAGMENT; n = n->parent)
        if (node_is(n, W_form))
            return n;
    return field->form && node_root(field->form) == node_root(field) ? field->form : NULL;
}

// The next field of a form, or the first one after NULL.
static struct node *next_field(const struct node *form, const struct node *before) {
    struct node *n = before ? node_next(before, NULL) : now.page.root;
    while (n && !(field_is(n) && form_of(n) == form))
        n = node_next(n, NULL);
    return n;
}

static void add_options(const struct node *select, const char *name) {
    char text[1000];
    for (const struct node *o = select->first; o; o = node_next(o, select)) {
        if (!node_is(o, W_option) || !(o->state & CHECKED) || field_is_off(o))
            continue;
        const char *value = option_value(o, text, sizeof text);
        add_field(name, value, strlen(value));
    }
}

static void add_fields(const struct node *form, struct node *button, float x, float y) {
    for (struct node *n = NULL; (n = next_field(form, n));) {
        const int kind = field_kind(n);
        const char *name = node_value(n, W_name) ? node_value(n, W_name) : "";
        if (field_is_off(n) || (button_type(n) && n != button) || ((kind == CHECK_FIELD || kind == RADIO_FIELD) && !(n->state & CHECKED)))
            continue;
        if (kind == IMAGE_FIELD) {   // where on the picture someone clicked
            const struct area a = n->box ? outside_window(n->box) : (struct area){ 0 };
            for (int i = 0; i < 2; i++) {
                char part[300], place[20];
                snprintf(part, sizeof part, "%s%s%c", name, *name ? "." : "", "xy"[i]);
                snprintf(place, sizeof place, "%d", (int)max2(0, i ? y - a.y : x - a.x));
                add_field(part, place, strlen(place));
            }
            continue;
        }
        if (!*name || node_is(n, W_fieldset))
            continue;
        if (node_is(n, W_select)) {
            add_options(n, name);
            continue;
        }
        for (int i = 0; kind == FILE_FIELD && (!i || upload_of(n, i)); i++)
            add_file(name, upload_of(n, i));
        if (kind == FILE_FIELD)
            continue;
        size_t length;
        const char *value = field_text(n, &length);
        if (kind == CHECK_FIELD || kind == RADIO_FIELD)
            value = node_has(n, W_value) ? value : "on";
        else if (kind == BUTTON_FIELD)
            value = field_label(n);
        else if (!strcmp(name, "_charset_"))
            value = encoding_name(encoding);
        add_field(name, value, strlen(value));
    }
}

static const char *wish(const struct node *form, const struct node *button, word of_form, word of_button) {
    const char *value = button ? node_value(button, of_button) : NULL;
    return value ? value : node_value(form, of_form);
}

int form_send(struct node *form, struct node *button, float x, float y) {
    static struct wanted w;
    if (!form)
        return 0;
    const char *action = wish(form, button, W_action, W_formaction), *method = wish(form, button, W_method, W_formmethod);
    const char *type = wish(form, button, W_enctype, W_formenctype);
    const int is_post = method && !strcasecmp(method, "post"), in_parts = is_post && type && !strcasecmp(type, "multipart/form-data");
    memcpy(w.address, now.base, sizeof w.address);
    if ((method && !strcasecmp(method, "dialog")) || !follow_link(w.address, action && *action ? action : now.address) || !scheme_of(w.address))
        return 0;
    data.count = 0;
    *boundary = 0;
    choose_encoding(form);
    if (in_parts)
        snprintf(boundary, sizeof boundary, "---------------------------%020llu", (unsigned long long)page_time * 7919);
    add_fields(form, button, x, y);
    if (in_parts) {
        add_text("--");
        add_text(boundary);
        add_text("--\r\n");
    }
    const size_t kept = strcspn(w.address, "?");
    if (is_post ? data.count > FORM_ROOM : kept + data.count + 2 > sizeof w.address)
        return 0;  // shortcut: a form that's too big stays where it is, say so if anyone ever runs into it
    if (!is_post) {
        w.address[kept] = '?';
        memcpy(w.address + kept + 1, data.count ? data.items : "", data.count);
        w.address[kept + 1 + data.count] = 0;
    }
    memcpy(w.from, now.address, sizeof w.from);
    w.is_page = 1;
    w.is_form = is_post;
    w.body = (uint64_t)data.items;
    w.size = data.count;
    snprintf(w.type, sizeof w.type, in_parts ? "multipart/form-data; boundary=%s" : "application/x-www-form-urlencoded", boundary);
    now.link = NULL;
    now.form = &w;
    return LEAVES;
}

void form_forget(void) {
    free(data.items);
    memset(&data, 0, sizeof data);
}

int form_enter(struct node *field) {
    struct node *form = form_of(field);
    int count = 0;
    for (struct node *n = NULL; form && (n = next_field(form, n));) {
        if (is_submit(n))        // it's as if someone clicked on the first button
            return field_is_off(n) ? 0 : form_send(form, n, 0, 0);
        count += field_kind(n) == TEXT_FIELD || field_kind(n) == DATE_FIELD;
    }
    return count == 1 ? form_send(form, NULL, 0, 0) : 0;
}

void form_reset(struct node *form) {
    for (struct node *n = NULL; (n = next_field(form, n));)
        field_reset(n);
}

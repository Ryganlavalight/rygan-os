// The JavaScript engine: QuickJS, and what a browser needs on top of it. See script.c for when scripts run.
#pragma once
#include <time.h>
#include "base.h"
#define CONFIG_TEMPORAL_INTL     // dates, numbers and words in all languages
#include "quickjs.h"

JSRuntime *engine_new(void);     // its memory comes from base.c, so all of it goes with the page

// A module is a script that says which others it needs. These come from the web, so it has to wait until all of them are here.
JSModuleDef *engine_module(JSContext *ctx, const char *text, size_t length, const char *address);  // reads it. NULL if it's broken
JSModuleDef *engine_need(JSModuleDef *module, int i);        // the modules that one needs, one after the other, and then NULL
int engine_connect(JSContext *ctx, JSModuleDef *module);     // with those that it needs. 0 if one of them isn't here
JSValue engine_run(JSContext *ctx, JSModuleDef *module);     // returns a promise
// What a promise that failed has to do with modules. OF_MODULE: the one from engine_run(). OF_ENGINE: another one that QuickJS makes only for itself.
enum { NO_MODULE, OF_MODULE, OF_ENGINE };
int engine_promise(JSContext *ctx, JSValueConst promise);
void engine_set_kind(JSContext *ctx, JSModuleDef *module, JSValueConst attributes);  // like { type: "json" }

// Runs what's waiting in the queue: what comes after an await, for example. Returns 0 if there was nothing. An import() waits until
// module_import() says that the module is here.
int engine_work(JSContext *ctx);
int engine_imports(JSContext *ctx);                          // asks again for all that wait, and returns how many still do

const char *engine_script(JSContext *ctx);                   // the address of the script that's running. JS_FreeCString() frees it

// Things that belong to an object, but that pages can't see. `which` is a number below HIDDEN.
enum { HIDDEN = 32 };
JSValue engine_remembered(JSContext *ctx, JSValueConst object, int which);  // undefined if there's nothing
void engine_remember(JSContext *ctx, JSValueConst object, int which, JSValueConst value);

// For objects whose properties come from the page, like the numbers and the names in a list.
int engine_fits(JSContext *ctx, const char *pattern, const char *text);  // whether all of a text fits the pattern of its field. A wrong pattern fits
int engine_index(JSAtom name);                               // -1 if it's no number
const char *engine_name(JSContext *ctx, JSAtom name);        // or NULL if it's a symbol. JS_FreeCString() frees it
word engine_word(JSContext *ctx, JSAtom name);               // W_NONE if nothing on the page has this name
int engine_inherits(JSContext *ctx, JSValueConst object, JSAtom name);  // whether all objects of this kind have it, like "length"
int engine_set(JSContext *ctx, JSValueConst object, JSAtom name, JSValueConst value, JSValueConst receiver, int flags);  // sets it like in any other object
int engine_found(JSContext *ctx, JSPropertyDescriptor *to, JSValue value);  // returns 0 if it's undefined
int engine_numbers(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, uint32_t wanted);  // 0, 1, 2 and so on

// In zones.c
void zones_start(void);                                      // before the first script runs
struct tm *local_time(const time_t *when, struct tm *time);  // only fills in how many seconds it's ahead of UTC here

// In modules.c. These take the names that modules have for each other, like "./tools.js", and the script that has them.
char *module_address(JSContext *ctx, const char *from, const char *name);  // from js_malloc(), or NULL with an exception
void module_needs(const char *address, JSValueConst attributes);           // the one that's being read now needs that one
int module_import(JSContext *ctx, const char *from, const char *name, JSValueConst attributes);  // 1 if it's here, 0 if it isn't yet,
                                                                                                  // or -1 with an exception

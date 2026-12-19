// Generated into the watch host only. Keep proxy symbols out of ELF dynamic
// lookup even when the host executable is linked with --export-dynamic.
#ifdef __ELF__
#pragma GCC visibility push(hidden)
#endif
#include "eidos_ui.h"
#ifdef __ELF__
#pragma GCC visibility pop
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
typedef wchar_t PathChar;
#define WIDE_FORMAT(format) L##format
#define FORMAT_PATH(buffer, format, ...) swprintf(buffer, 32768, WIDE_FORMAT(format), __VA_ARGS__)
#define LIBRARY "%ls/story-%lu.dll"
#else
#include <dlfcn.h>
typedef char PathChar;
#define FORMAT_PATH(buffer, format, ...) snprintf(buffer, 32768, format, __VA_ARGS__)
#ifdef __APPLE__
#define LIBRARY "%s/story-%lu.dylib"
#else
#define LIBRARY "%s/story-%lu.so"
#endif
#endif

typedef struct Story {
    EidosBytes (*eidos_story_save_v1)(void);
    int32_t (*eidos_story_restore_v1)(EidosBytes);
    /* FIELDS */
} Story;

// Hosts see only the wrapper. The old host may still dispatch events and
// destroy its Rust UI after a new generation becomes active.
struct EidosUi {
    Story owner;
    EidosUi *inner;
    int secondary;
};

static Story current_story;
static Story *active;
static unsigned secondary_count;
static unsigned long attempted;
static PathChar path_buffer[32768];

static EidosUi *failure(const char *reason) {
    fprintf(stderr, "Eidos Gallery: %s\n", reason);
    return NULL;
}

static int bind_story(Story *story) {
    // Never unload a module, including a rejected one. Its initializers or
    // Rust TLS may already have registered callbacks into the image.
#ifdef _WIN32
    HMODULE module = LoadLibraryW(path_buffer);
    if (!module) {
        fprintf(stderr, "LoadLibraryW failed (%lu)\n", GetLastError());
        return 0;
    }
#define SYMBOL(name) FARPROC symbol = GetProcAddress(module, name)
#else
    void *module = dlopen(path_buffer, RTLD_NOW | RTLD_LOCAL);
    if (!module) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 0;
    }
#define SYMBOL(name) void *symbol = dlsym(module, name)
#endif
#define BIND(name) do { \
    SYMBOL(#name); \
    if (!symbol) { failure("missing export " #name); return 0; } \
    memcpy(&story->name, &symbol, sizeof story->name); \
} while (0)
    BIND(eidos_story_save_v1);
    BIND(eidos_story_restore_v1);
    /* BINDINGS */
    return 1;
}

static EidosUi *wrap(Story *story, EidosUi *inner, int secondary) {
    if (!inner) return NULL;
    EidosUi *app = (EidosUi *)malloc(sizeof *app);
    if (!app) {
        story->eidos_ui_destroy(inner);
        return failure("out of memory");
    }
    app->owner = *story;
    app->inner = inner;
    app->secondary = secondary;
    if (secondary) ++secondary_count;
    return app;
}

EidosUi *eidos_story_poll(void) {
    // Token-only window events have no generation identifier.
    if (secondary_count) return NULL;
#ifdef _WIN32
    const wchar_t *dir = _wgetenv(L"EIDOS_STORY_DIR");
    if (!dir || !((dir[0] >= L'A' && dir[0] <= L'Z') ||
                  (dir[0] >= L'a' && dir[0] <= L'z')) ||
        dir[1] != L':' || (dir[2] != L'\\' && dir[2] != L'/'))
        return failure("expected absolute EIDOS_STORY_DIR");
    int length = FORMAT_PATH(path_buffer, "%ls/current", dir);
#else
    const char *dir = getenv("EIDOS_STORY_DIR");
    if (!dir || dir[0] != '/') return failure("expected absolute EIDOS_STORY_DIR");
    int length = FORMAT_PATH(path_buffer, "%s/current", dir);
#endif
    if (length < 0 || length >= 32768) return failure("directory path too long");
#ifdef _WIN32
    FILE *file = _wfopen(path_buffer, L"r");
#else
    FILE *file = fopen(path_buffer, "r");
#endif
    if (!file) return failure("cannot read current");
    unsigned long generation = 0;
    int ch, digits = 0;
    while ((ch = fgetc(file)) >= '0' && ch <= '9' && ++digits <= 9)
        generation = generation * 10 + (unsigned)(ch - '0');
    if (ch == '\n') ch = fgetc(file);
    int valid = generation && ch == EOF && !ferror(file);
    fclose(file);
    if (!valid) return failure("invalid generation");
    if (generation <= attempted) return NULL;
    attempted = generation;
    length = FORMAT_PATH(path_buffer, LIBRARY, dir, generation);
    if (length < 0 || length >= 32768) return failure("library path too long");

    Story next;
    if (!bind_story(&next))
        return failure("cannot load story library");
    if (active && next.eidos_story_restore_v1(active->eidos_story_save_v1()) != 1)
        return failure("state restore failed");
    EidosUi *app = wrap(&next, next.eidos_app_create(), 0);
    if (!app) return failure("app creation failed");
    current_story = next;
    active = &current_story;
    return app;
}

EidosUi *eidos_app_create(void) {
    return active ? wrap(active, active->eidos_app_create(), 0) : eidos_story_poll();
}

EidosUi *eidos_window_claim(uint64_t token) {
    return wrap(active, active->eidos_window_claim(token), 1);
}

void eidos_ui_destroy(EidosUi *app) {
    if (!app) return;
    app->owner.eidos_ui_destroy(app->inner);
    if (app->secondary) --secondary_count;
    free(app);
}

/* WRAPPERS */

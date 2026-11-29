#include <furi.h>

#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <storage/storage.h>
#include <lib/toolbox/path.h>

#include "quac.h"
#include "scenes.h"
#include "scene_action_ir_remote.h"
#include "../actions/action.h"
#include "../views/ir_remote_view.h"

// ---- small case-insensitive helpers ----
static void irr_lower(const char* s, char* out, size_t out_sz) {
    size_t j = 0;
    for(size_t i = 0; s[i] && j < out_sz - 1; i++) {
        char c = s[i];
        if(c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        out[j++] = c;
    }
    out[j] = '\0';
}
static bool irr_ihas(const char* hay, const char* needle_lc) {
    char buf[64];
    irr_lower(hay, buf, sizeof(buf));
    return strstr(buf, needle_lc) != NULL;
}
static bool irr_ieq(const char* s, const char* lc) {
    char buf[64];
    irr_lower(s, buf, sizeof(buf));
    return strcmp(buf, lc) == 0;
}

// Default button priority: Power, Input, arrows, OK, Vol, Ch, Mute, Home, Menu, Back, Settings,
// digits, then everything else in file order.
static int irr_priority(const char* n) {
    if(irr_ihas(n, "power")) return 0;
    if(irr_ihas(n, "input") || irr_ihas(n, "source")) return 1;
    if(irr_ieq(n, "up")) return 2;
    if(irr_ieq(n, "down")) return 3;
    if(irr_ieq(n, "left")) return 4;
    if(irr_ieq(n, "right")) return 5;
    if(irr_ieq(n, "ok") || irr_ieq(n, "enter") || irr_ieq(n, "select")) return 6;
    if(irr_ihas(n, "vol") && irr_ihas(n, "up")) return 7;
    if(irr_ihas(n, "vol") && (irr_ihas(n, "dn") || irr_ihas(n, "down"))) return 8;
    if(irr_ihas(n, "ch") && (irr_ihas(n, "next") || irr_ihas(n, "up"))) return 9;
    if(irr_ihas(n, "ch") && (irr_ihas(n, "prev") || irr_ihas(n, "dn") || irr_ihas(n, "down")))
        return 10;
    if(irr_ihas(n, "mute")) return 11;
    if(irr_ihas(n, "home")) return 12;
    if(irr_ihas(n, "menu")) return 13;
    if(irr_ihas(n, "back") || irr_ihas(n, "exit")) return 14;
    if(irr_ihas(n, "setting") || irr_ihas(n, "setup")) return 15;
    if(n[0] >= '0' && n[0] <= '9' && n[1] == '\0') return 20 + (n[0] - '0');
    return 100;
}

// Order sidecar lives next to the source item as a HIDDEN dotfile (.<name>.order),
// so Quac ignores it (dotfiles are hidden) and reorder never touches it.
static void irr_sidecar_path(App* app, FuriString* out) {
    FuriString* dir = furi_string_alloc();
    FuriString* base = furi_string_alloc();
    path_extract_dirname(furi_string_get_cstr(app->ir_remote_src), dir);
    path_extract_filename(app->ir_remote_src, base, false);
    furi_string_printf(
        out, "%s/.%s.order", furi_string_get_cstr(dir), furi_string_get_cstr(base));
    furi_string_free(dir);
    furi_string_free(base);
}

// Build the display->file order. Prefer a saved sidecar; else the smart default.
static void irr_build_order(App* app, uint32_t* order, size_t count) {
    for(size_t i = 0; i < count; i++) order[i] = (uint32_t)i;
    if(count < 2) return;

    // Try sidecar (list of command names, one per line, in display order)
    FuriString* sidecar = furi_string_alloc();
    irr_sidecar_path(app, sidecar);
    bool used_sidecar = false;

    if(storage_file_exists(app->storage, furi_string_get_cstr(sidecar))) {
        FuriString* content = furi_string_alloc();
        File* f = storage_file_alloc(app->storage);
        if(storage_file_open(
               f, furi_string_get_cstr(sidecar), FSAM_READ, FSOM_OPEN_EXISTING)) {
            char buf[128];
            size_t r;
            while((r = storage_file_read(f, buf, sizeof(buf))) > 0) {
                for(size_t k = 0; k < r; k++) furi_string_push_back(content, buf[k]);
            }
        }
        storage_file_close(f);
        storage_file_free(f);

        bool* done = malloc(sizeof(bool) * count);
        for(size_t i = 0; i < count; i++) done[i] = false;
        size_t pos = 0;

        FuriString* line = furi_string_alloc();
        size_t clen = furi_string_size(content);
        for(size_t i = 0; i <= clen; i++) {
            char c = (i < clen) ? furi_string_get_char(content, i) : '\n';
            if(c == '\n' || c == '\r') {
                furi_string_trim(line);
                if(furi_string_size(line)) {
                    for(size_t j = 0; j < count; j++) {
                        if(!done[j] &&
                           furi_string_cmp(line, app->ir_remote_names[j]) == 0) {
                            order[pos++] = (uint32_t)j;
                            done[j] = true;
                            break;
                        }
                    }
                }
                furi_string_reset(line);
            } else {
                furi_string_push_back(line, c);
            }
        }
        furi_string_free(line);
        // Append any commands the sidecar didn't mention, in file order
        for(size_t j = 0; j < count; j++) {
            if(!done[j]) order[pos++] = (uint32_t)j;
        }
        used_sidecar = (pos == count);
        free(done);
        furi_string_free(content);
    }
    furi_string_free(sidecar);

    if(used_sidecar) return;

    // Smart default: stable insertion sort by priority (ties keep file order)
    int* prio = malloc(sizeof(int) * count);
    for(size_t i = 0; i < count; i++)
        prio[i] = irr_priority(furi_string_get_cstr(app->ir_remote_names[i]));
    for(size_t i = 1; i < count; i++) {
        uint32_t key = order[i];
        int pk = prio[key];
        size_t j = i;
        while(j > 0 && prio[order[j - 1]] > pk) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = key;
    }
    free(prio);
}

// Persist the current display order to the sidecar (command names, one per line)
static void scene_action_ir_remote_save(void* context) {
    App* app = context;
    if(!furi_string_size(app->ir_remote_src) || app->ir_remote_count == 0) return;

    FuriString* sidecar = furi_string_alloc();
    irr_sidecar_path(app, sidecar);
    File* f = storage_file_alloc(app->storage);
    if(storage_file_open(
           f, furi_string_get_cstr(sidecar), FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        for(size_t i = 0; i < app->ir_remote_count; i++) {
            const char* ln = furi_string_get_cstr(app->ir_remote_display[i]);
            storage_file_write(f, ln, strlen(ln));
            storage_file_write(f, "\n", 1);
        }
        FURI_LOG_I(TAG, "Saved IR remote order: %s", furi_string_get_cstr(sidecar));
    } else {
        FURI_LOG_E(TAG, "Failed to save IR remote order");
    }
    storage_file_close(f);
    storage_file_free(f);
    furi_string_free(sidecar);
}

// Collect the .ir files inside a folder into names[] (pretty labels) + paths[] (full paths).
static size_t irr_load_folder(App* app) {
    size_t count = 0;
    File* dir = storage_file_alloc(app->storage);
    // First pass: count .ir files
    if(storage_dir_open(dir, furi_string_get_cstr(app->ir_remote_path))) {
        FileInfo info;
        char name[256];
        while(storage_dir_read(dir, &info, name, sizeof(name))) {
            if(!(info.flags & FSF_DIRECTORY)) {
                size_t l = strlen(name);
                if(l > 3 && strcmp(name + l - 3, ".ir") == 0) count++;
            }
        }
    }
    storage_dir_close(dir);

    app->ir_remote_names = NULL;
    app->ir_remote_paths = NULL;
    if(count == 0) {
        storage_file_free(dir);
        return 0;
    }

    app->ir_remote_names = malloc(sizeof(FuriString*) * count);
    app->ir_remote_paths = malloc(sizeof(FuriString*) * count);
    size_t i = 0;
    if(storage_dir_open(dir, furi_string_get_cstr(app->ir_remote_path))) {
        FileInfo info;
        char name[256];
        while(storage_dir_read(dir, &info, name, sizeof(name)) && i < count) {
            if(info.flags & FSF_DIRECTORY) continue;
            size_t l = strlen(name);
            if(l <= 3 || strcmp(name + l - 3, ".ir") != 0) continue;
            app->ir_remote_paths[i] =
                furi_string_alloc_printf("%s/%s", furi_string_get_cstr(app->ir_remote_path), name);
            // label = filename without .ir, prettified
            FuriString* label = furi_string_alloc_set_str(name);
            furi_string_left(label, l - 3); // strip .ir
            item_prettify_name(label);
            app->ir_remote_names[i] = label;
            i++;
        }
    }
    storage_dir_close(dir);
    storage_file_free(dir);
    return i;
}

// Fired by the view when the user presses OK on a button.
// index = command index within a single .ir (file mode), or paths[] index (folder mode).
static void scene_action_ir_remote_tx(void* context, uint32_t index) {
    App* app = context;
    notification_message(app->notifications, &sequence_blink_start_blue);
    FuriString* error = furi_string_alloc();
    if(app->ir_remote_folder_mode) {
        if(index < app->ir_remote_count) {
            action_ir_tx(app, app->ir_remote_paths[index], error);
        }
    } else {
        action_ir_tx_index(app, app->ir_remote_path, index, error);
    }
    if(furi_string_size(error)) {
        FURI_LOG_E(TAG, "%s", furi_string_get_cstr(error));
        notification_message(app->notifications, &sequence_error);
    }
    furi_string_free(error);
    notification_message(app->notifications, &sequence_blink_stop);
}

void scene_action_ir_remote_on_enter(void* context) {
    App* app = context;

    // Load button labels: either every command in a single .ir file, or every
    // .ir file inside a folder (folder mode).
    app->ir_remote_names = NULL;
    if(app->ir_remote_folder_mode) {
        app->ir_remote_count = irr_load_folder(app);
    } else {
        app->ir_remote_count =
            action_ir_load_names(app, app->ir_remote_path, &app->ir_remote_names);
    }
    size_t count = app->ir_remote_count;

    // Build display order + the display-label pointer array
    app->ir_remote_order = malloc(sizeof(uint32_t) * (count ? count : 1));
    irr_build_order(app, app->ir_remote_order, count);

    app->ir_remote_display = malloc(sizeof(FuriString*) * (count ? count : 1));
    for(size_t i = 0; i < count; i++) {
        app->ir_remote_display[i] = app->ir_remote_names[app->ir_remote_order[i]];
    }

    ir_remote_view_set_data(
        app->ir_remote_view,
        furi_string_get_cstr(app->ir_remote_title),
        app->ir_remote_display,
        app->ir_remote_order,
        count);
    ir_remote_view_set_tx_callback(app->ir_remote_view, scene_action_ir_remote_tx, app);
    ir_remote_view_set_save_callback(app->ir_remote_view, scene_action_ir_remote_save, app);

    view_dispatcher_switch_to_view(app->view_dispatcher, QView_IRRemote);
}

bool scene_action_ir_remote_on_event(void* context, SceneManagerEvent event) {
    UNUSED(context);
    UNUSED(event);
    return false;
}

void scene_action_ir_remote_on_exit(void* context) {
    App* app = context;
    // Detach borrowed pointers from the view model before freeing them
    ir_remote_view_set_data(app->ir_remote_view, "", NULL, NULL, 0);
    action_ir_free_names(app->ir_remote_names, app->ir_remote_count);
    app->ir_remote_names = NULL;
    if(app->ir_remote_display) {
        free(app->ir_remote_display);
        app->ir_remote_display = NULL;
    }
    if(app->ir_remote_order) {
        free(app->ir_remote_order);
        app->ir_remote_order = NULL;
    }
    if(app->ir_remote_paths) {
        for(size_t i = 0; i < app->ir_remote_count; i++) {
            if(app->ir_remote_paths[i]) furi_string_free(app->ir_remote_paths[i]);
        }
        free(app->ir_remote_paths);
        app->ir_remote_paths = NULL;
    }
    app->ir_remote_count = 0;
    app->ir_remote_folder_mode = false;
}

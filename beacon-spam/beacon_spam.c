// WiFi Beacon Spam - make named SSID lists on the Flipper (or drop a .txt on
// the SD card), pick one, and transmit it on a Marauder-firmware dev board
// over the expansion UART.
// Made by DaGromflomite. Built with Claude.
// Use only on networks/airspace you are authorized to test.

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include <furi_hal_serial_control.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_input.h>
#include <gui/modules/popup.h>
#include <gui/modules/text_box.h>
#include <gui/modules/dialog_ex.h>
#include <storage/storage.h>
#include <dialogs/dialogs.h>
#include <expansion/expansion.h>
#include <momentum/momentum.h>

#define TAG "BeaconSpam"

#define MAX_SSIDS   64
#define SSID_MAXLEN 32
#define NAME_MAXLEN 32
#define BAUDRATE    115200

#define SAVE_DIR  EXT_PATH("apps_data/beacon_spam")
#define LISTS_DIR SAVE_DIR "/lists"
#define SAVE_FILE SAVE_DIR "/current.txt"

typedef enum {
    ViewSubmenu, // main menu
    ViewBuilder, // "Make a List" add-another menu
    ViewTextInput,
    ViewPopup,
    ViewAbout,
    ViewListEdit, // view / edit queued list
    ViewConfirm, // delete-SSID confirm
    ViewConfirmDel, // delete-saved-list confirm
} ViewId;

// main menu
typedef enum {
    M_Make,
    M_Pick,
    M_Transmit,
    M_Stop,
    M_View,
    M_DeleteSaved,
    M_Random,
    M_About,
} MenuItem;

// builder menu
typedef enum {
    B_Add,
    B_Save,
    B_Discard,
} BuilderItem;

typedef enum {
    IN_BuildSsid,
    IN_SaveName,
} InputMode;

static const char ABOUT_TEXT[] =
    "WiFi Beacon Spam\n"
    "Made by DaGromflomite\n"
    "\n"
    "Drives a WiFi dev board\n"
    "running Marauder firmware\n"
    "over the GPIO UART.\n"
    "\n"
    "HOW TO USE:\n"
    " 1) Make a List - add\n"
    "    SSIDs one by one,\n"
    "    then Save & name it.\n"
    " 2) Pick List - choose a\n"
    "    saved list to queue.\n"
    " 3) Transmit - broadcast\n"
    "    the queued list.\n"
    " 4) Stop Transmitting\n"
    "    when you are done.\n"
    "\n"
    "NO-TYPING OPTION:\n"
    "Drop a .txt file in this\n"
    "folder on the SD card:\n"
    "  apps_data/beacon_spam/lists/\n"
    "One SSID per line, max 32\n"
    "chars each, up to 64 names.\n"
    "Then use Pick List.\n"
    "\n"
    "Only use on networks or\n"
    "airspace you own or are\n"
    "authorized to test.\n";

typedef struct {
    Gui* gui;
    ViewDispatcher* vd;
    Submenu* submenu;
    Submenu* builder;
    Submenu* list_menu;
    TextInput* text_input;
    Popup* popup;
    TextBox* about;
    DialogEx* confirm;
    DialogEx* confirm_del;
    Storage* storage;
    DialogsApp* dialogs;
    FuriHalSerialHandle* serial;
    InputMode input_mode;
    size_t pending_delete;
    bool transmitting;
    char input[NAME_MAXLEN + 1];
    char confirm_name[SSID_MAXLEN + 1];
    char list_name[NAME_MAXLEN + 1];
    char del_path[160];
    char del_name[NAME_MAXLEN + 1];
    char header[48];
    char builder_header[40];
    char list_header[40];
    char popup_text[64];
    char* ssids[MAX_SSIDS];
    size_t ssid_count;
} App;

// ---- UART ----------------------------------------------------------------

static void beacon_send(App* app, const char* s) {
    if(app->serial) {
        furi_hal_serial_tx(app->serial, (const uint8_t*)s, strlen(s));
    }
}

static void beacon_rx_cb(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    UNUSED(context);
    if(event == FuriHalSerialRxEventData) {
        (void)furi_hal_serial_async_rx(handle); // drain the board's output
    }
}

// ---- list storage --------------------------------------------------------

static void ssids_free(App* app) {
    for(size_t i = 0; i < app->ssid_count; i++) {
        free(app->ssids[i]);
        app->ssids[i] = NULL;
    }
    app->ssid_count = 0;
}

static void ssids_add(App* app, const char* name) {
    if(app->ssid_count >= MAX_SSIDS) return;
    if(name[0] == '\0') return;
    char clean[SSID_MAXLEN + 1];
    strncpy(clean, name, SSID_MAXLEN);
    clean[SSID_MAXLEN] = '\0';
    for(char* p = clean; *p; p++) {
        if(*p == '"') *p = '\'';
    }
    app->ssids[app->ssid_count] = strdup(clean);
    if(app->ssids[app->ssid_count]) app->ssid_count++;
}

static void write_list(App* app, const char* path) {
    storage_common_mkdir(app->storage, SAVE_DIR);
    File* f = storage_file_alloc(app->storage);
    if(storage_file_open(f, path, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        for(size_t i = 0; i < app->ssid_count; i++) {
            storage_file_write(f, app->ssids[i], strlen(app->ssids[i]));
            storage_file_write(f, "\n", 1);
        }
    }
    storage_file_close(f);
    storage_file_free(f);
}

static void load_list(App* app, const char* path, bool clear_first) {
    if(clear_first) ssids_free(app);
    File* f = storage_file_alloc(app->storage);
    if(storage_file_open(f, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        uint64_t size = storage_file_size(f);
        if(size > 0 && size < 64 * 1024) {
            char* buf = malloc(size + 1);
            if(buf) {
                uint64_t rd = storage_file_read(f, buf, size);
                buf[rd] = '\0';
                char* line = buf;
                while(line && *line) {
                    char* nl = strchr(line, '\n');
                    if(nl) *nl = '\0';
                    size_t ll = strlen(line);
                    if(ll && line[ll - 1] == '\r') line[ll - 1] = '\0';
                    if(line[0]) ssids_add(app, line);
                    line = nl ? nl + 1 : NULL;
                }
                free(buf);
            }
        }
    }
    storage_file_close(f);
    storage_file_free(f);
}

static void ssids_save_current(App* app) {
    write_list(app, SAVE_FILE);
}

static void sanitize_name(char* s) {
    for(char* p = s; *p; p++) {
        if(*p == '/' || *p == '\\' || *p == '"' || *p == ':') *p = '_';
    }
}

// ---- forward decls -------------------------------------------------------

static void submenu_cb(void* context, uint32_t index);
static void builder_cb(void* context, uint32_t index);
static void rebuild_list_menu(App* app);
static void list_menu_cb(void* context, uint32_t index);
static void start_ssid_input(App* app);
static void text_input_done_cb(void* context);

// ---- main menu -----------------------------------------------------------

static void rebuild_submenu(App* app) {
    submenu_reset(app->submenu);
    if(app->list_name[0]) {
        snprintf(
            app->header, sizeof(app->header), "Queued: %s (%u)", app->list_name,
            (unsigned)app->ssid_count);
    } else if(app->ssid_count > 0) {
        snprintf(app->header, sizeof(app->header), "Unsaved list (%u)", (unsigned)app->ssid_count);
    } else {
        snprintf(app->header, sizeof(app->header), "WiFi Beacon Spam - no list");
    }
    submenu_set_header(app->submenu, app->header);
    submenu_add_item(app->submenu, "Make a List", M_Make, submenu_cb, app);
    submenu_add_item(app->submenu, "Pick List", M_Pick, submenu_cb, app);
    submenu_add_item(app->submenu, "Transmit", M_Transmit, submenu_cb, app);
    submenu_add_item(app->submenu, "Stop Transmitting", M_Stop, submenu_cb, app);
    submenu_add_item(app->submenu, "View / Edit List", M_View, submenu_cb, app);
    submenu_add_item(app->submenu, "Delete Saved List", M_DeleteSaved, submenu_cb, app);
    submenu_add_item(app->submenu, "Spam 20 Random", M_Random, submenu_cb, app);
    submenu_add_item(app->submenu, "About", M_About, submenu_cb, app);
}

static void show_popup(App* app, const char* header, const char* text) {
    popup_reset(app->popup);
    popup_set_header(app->popup, header, 64, 8, AlignCenter, AlignTop);
    popup_set_text(app->popup, text, 64, 32, AlignCenter, AlignCenter);
    view_dispatcher_switch_to_view(app->vd, ViewPopup);
}

// ---- builder (Make a List) ----------------------------------------------

static void rebuild_builder(App* app) {
    submenu_reset(app->builder);
    snprintf(
        app->builder_header, sizeof(app->builder_header), "Building list: %u names",
        (unsigned)app->ssid_count);
    submenu_set_header(app->builder, app->builder_header);
    submenu_add_item(app->builder, "Add another SSID", B_Add, builder_cb, app);
    submenu_add_item(app->builder, "Save List (name it)", B_Save, builder_cb, app);
    submenu_add_item(app->builder, "Discard", B_Discard, builder_cb, app);
}

static void start_ssid_input(App* app) {
    app->input_mode = IN_BuildSsid;
    memset(app->input, 0, sizeof(app->input));
    text_input_reset(app->text_input);
    snprintf(app->builder_header, sizeof(app->builder_header), "SSID #%u", (unsigned)(app->ssid_count + 1));
    text_input_set_header_text(app->text_input, app->builder_header);
    text_input_set_result_callback(
        app->text_input, text_input_done_cb, app, app->input, SSID_MAXLEN + 1, true);
    view_dispatcher_switch_to_view(app->vd, ViewTextInput);
}

static void builder_cb(void* context, uint32_t index) {
    App* app = context;
    switch(index) {
    case B_Add:
        if(app->ssid_count >= MAX_SSIDS) {
            show_popup(app, "Full", "Max 64 SSIDs reached");
            return;
        }
        start_ssid_input(app);
        break;
    case B_Save:
        if(app->ssid_count == 0) {
            show_popup(app, "Empty", "Add at least one SSID");
            return;
        }
        app->input_mode = IN_SaveName;
        memset(app->input, 0, sizeof(app->input));
        text_input_reset(app->text_input);
        text_input_set_header_text(app->text_input, "Name this list");
        text_input_set_result_callback(
            app->text_input, text_input_done_cb, app, app->input, NAME_MAXLEN + 1, true);
        view_dispatcher_switch_to_view(app->vd, ViewTextInput);
        break;
    case B_Discard:
        ssids_free(app);
        app->list_name[0] = '\0';
        ssids_save_current(app);
        rebuild_submenu(app);
        view_dispatcher_switch_to_view(app->vd, ViewSubmenu);
        break;
    default:
        break;
    }
}

static void text_input_done_cb(void* context) {
    App* app = context;
    if(app->input_mode == IN_BuildSsid) {
        ssids_add(app, app->input);
        ssids_save_current(app);
        rebuild_builder(app);
        view_dispatcher_switch_to_view(app->vd, ViewBuilder);
    } else { // IN_SaveName
        sanitize_name(app->input);
        if(app->input[0] == '\0') {
            view_dispatcher_switch_to_view(app->vd, ViewBuilder);
            return;
        }
        storage_common_mkdir(app->storage, SAVE_DIR);
        storage_common_mkdir(app->storage, LISTS_DIR);
        char path[128];
        snprintf(path, sizeof(path), "%s/%s.txt", LISTS_DIR, app->input);
        write_list(app, path);
        strncpy(app->list_name, app->input, NAME_MAXLEN);
        app->list_name[NAME_MAXLEN] = '\0';
        ssids_save_current(app);
        rebuild_submenu(app);
        snprintf(app->popup_text, sizeof(app->popup_text), "%s (%u SSIDs)\nready to Transmit", app->list_name, (unsigned)app->ssid_count);
        show_popup(app, "List Saved", app->popup_text);
    }
}

// ---- pick / transmit -----------------------------------------------------

static void do_pick(App* app) {
    storage_common_mkdir(app->storage, SAVE_DIR);
    storage_common_mkdir(app->storage, LISTS_DIR);
    FuriString* selected = furi_string_alloc();
    FuriString* start = furi_string_alloc_set(LISTS_DIR);
    DialogsFileBrowserOptions opt;
    dialog_file_browser_set_basic_options(&opt, ".txt", NULL);
    opt.base_path = LISTS_DIR;
    opt.hide_ext = false;
    bool picked = dialog_file_browser_show(app->dialogs, selected, start, &opt);
    if(picked) {
        const char* path = furi_string_get_cstr(selected);
        load_list(app, path, true);
        // derive list name from file
        const char* base = strrchr(path, '/');
        base = base ? base + 1 : path;
        strncpy(app->list_name, base, NAME_MAXLEN);
        app->list_name[NAME_MAXLEN] = '\0';
        char* dot = strstr(app->list_name, ".txt");
        if(dot) *dot = '\0';
        ssids_save_current(app);
        rebuild_submenu(app);
    }
    furi_string_free(selected);
    furi_string_free(start);
    view_dispatcher_switch_to_view(app->vd, ViewSubmenu);
}

static void do_transmit(App* app) {
    if(app->ssid_count == 0) {
        show_popup(app, "No List", "Make a List or Pick List first");
        return;
    }
    // Pager-style generous pacing: let Marauder settle after clearing, and
    // add each SSID slowly so none of the 'ssid -a -n' commands get dropped.
    beacon_send(app, "stopscan\n");
    furi_delay_ms(400);
    beacon_send(app, "clearlist -s\n");
    furi_delay_ms(1000);
    char buf[SSID_MAXLEN + 24];
    for(size_t i = 0; i < app->ssid_count; i++) {
        snprintf(buf, sizeof(buf), "ssid -a -n \"%s\"\n", app->ssids[i]);
        beacon_send(app, buf);
        furi_delay_ms(250);
    }
    furi_delay_ms(400);
    beacon_send(app, "attack -t beacon -l\n");
    app->transmitting = true;
    snprintf(
        app->popup_text, sizeof(app->popup_text), "%s (%u)\nStop Transmitting to end",
        app->list_name[0] ? app->list_name : "list", (unsigned)app->ssid_count);
    show_popup(app, "Transmitting", app->popup_text);
}

static void do_random(App* app) {
    beacon_send(app, "stopscan\n");
    furi_delay_ms(150);
    beacon_send(app, "clearlist -s\n");
    furi_delay_ms(200);
    beacon_send(app, "ssid -a -r -g 20\n");
    furi_delay_ms(200);
    beacon_send(app, "attack -t beacon -l\n");
    app->transmitting = true;
    show_popup(app, "Transmitting", "20 random SSIDs\nStop Transmitting to end");
}

static void do_stop(App* app) {
    beacon_send(app, "stopscan\n");
    app->transmitting = false;
    show_popup(app, "Stopped", "Transmission stopped");
}

// ---- delete a saved list -------------------------------------------------

static void confirm_del_result_cb(DialogExResult result, void* context) {
    App* app = context;
    if(result == DialogExResultRight) {
        storage_common_remove(app->storage, app->del_path);
        // if we deleted the currently queued list, clear the queue
        if(app->list_name[0] && strcmp(app->list_name, app->del_name) == 0) {
            ssids_free(app);
            app->list_name[0] = '\0';
            ssids_save_current(app);
            rebuild_submenu(app);
        }
        snprintf(app->popup_text, sizeof(app->popup_text), "Deleted %s", app->del_name);
        show_popup(app, "Deleted", app->popup_text);
    } else {
        view_dispatcher_switch_to_view(app->vd, ViewSubmenu);
    }
}

static void do_delete_saved(App* app) {
    storage_common_mkdir(app->storage, SAVE_DIR);
    storage_common_mkdir(app->storage, LISTS_DIR);
    FuriString* selected = furi_string_alloc();
    FuriString* start = furi_string_alloc_set(LISTS_DIR);
    DialogsFileBrowserOptions opt;
    dialog_file_browser_set_basic_options(&opt, ".txt", NULL);
    opt.base_path = LISTS_DIR;
    opt.hide_ext = false;
    bool picked = dialog_file_browser_show(app->dialogs, selected, start, &opt);
    if(picked) {
        const char* path = furi_string_get_cstr(selected);
        strncpy(app->del_path, path, sizeof(app->del_path) - 1);
        app->del_path[sizeof(app->del_path) - 1] = '\0';
        const char* base = strrchr(path, '/');
        base = base ? base + 1 : path;
        strncpy(app->del_name, base, NAME_MAXLEN);
        app->del_name[NAME_MAXLEN] = '\0';
        char* dot = strstr(app->del_name, ".txt");
        if(dot) *dot = '\0';
        dialog_ex_reset(app->confirm_del);
        dialog_ex_set_header(app->confirm_del, "Delete saved list?", 64, 12, AlignCenter, AlignCenter);
        dialog_ex_set_text(app->confirm_del, app->del_name, 64, 32, AlignCenter, AlignCenter);
        dialog_ex_set_left_button_text(app->confirm_del, "Cancel");
        dialog_ex_set_right_button_text(app->confirm_del, "Delete");
        dialog_ex_set_context(app->confirm_del, app);
        dialog_ex_set_result_callback(app->confirm_del, confirm_del_result_cb);
        view_dispatcher_switch_to_view(app->vd, ViewConfirmDel);
    } else {
        view_dispatcher_switch_to_view(app->vd, ViewSubmenu);
    }
    furi_string_free(selected);
    furi_string_free(start);
}

// ---- view / edit list ----------------------------------------------------

static void delete_ssid(App* app, size_t idx) {
    if(idx >= app->ssid_count) return;
    free(app->ssids[idx]);
    for(size_t i = idx; i + 1 < app->ssid_count; i++) {
        app->ssids[i] = app->ssids[i + 1];
    }
    app->ssid_count--;
    app->ssids[app->ssid_count] = NULL;
    ssids_save_current(app);
}

static void rebuild_list_menu(App* app) {
    submenu_reset(app->list_menu);
    snprintf(app->list_header, sizeof(app->list_header), "Tap to delete  (%u)", (unsigned)app->ssid_count);
    submenu_set_header(app->list_menu, app->list_header);
    if(app->ssid_count == 0) {
        submenu_add_item(app->list_menu, "(list empty - press Back)", 9999, list_menu_cb, app);
        return;
    }
    for(size_t i = 0; i < app->ssid_count; i++) {
        submenu_add_item(app->list_menu, app->ssids[i], i, list_menu_cb, app);
    }
}

static void confirm_result_cb(DialogExResult result, void* context) {
    App* app = context;
    if(result == DialogExResultRight) {
        delete_ssid(app, app->pending_delete);
        rebuild_submenu(app);
        rebuild_list_menu(app);
        if(app->ssid_count == 0) {
            view_dispatcher_switch_to_view(app->vd, ViewSubmenu);
        } else {
            view_dispatcher_switch_to_view(app->vd, ViewListEdit);
        }
    } else {
        view_dispatcher_switch_to_view(app->vd, ViewListEdit);
    }
}

static void list_menu_cb(void* context, uint32_t index) {
    App* app = context;
    if(index >= app->ssid_count) return;
    app->pending_delete = index;
    strncpy(app->confirm_name, app->ssids[index], SSID_MAXLEN);
    app->confirm_name[SSID_MAXLEN] = '\0';
    dialog_ex_reset(app->confirm);
    dialog_ex_set_header(app->confirm, "Delete SSID?", 64, 12, AlignCenter, AlignCenter);
    dialog_ex_set_text(app->confirm, app->confirm_name, 64, 32, AlignCenter, AlignCenter);
    dialog_ex_set_left_button_text(app->confirm, "Cancel");
    dialog_ex_set_right_button_text(app->confirm, "Delete");
    dialog_ex_set_context(app->confirm, app);
    dialog_ex_set_result_callback(app->confirm, confirm_result_cb);
    view_dispatcher_switch_to_view(app->vd, ViewConfirm);
}

// ---- main menu dispatch --------------------------------------------------

static void submenu_cb(void* context, uint32_t index) {
    App* app = context;
    switch(index) {
    case M_Make:
        ssids_free(app);
        app->list_name[0] = '\0';
        ssids_save_current(app);
        start_ssid_input(app);
        break;
    case M_Pick:
        do_pick(app);
        break;
    case M_Transmit:
        do_transmit(app);
        break;
    case M_Stop:
        do_stop(app);
        break;
    case M_View:
        rebuild_list_menu(app);
        view_dispatcher_switch_to_view(app->vd, ViewListEdit);
        break;
    case M_DeleteSaved:
        do_delete_saved(app);
        break;
    case M_Random:
        do_random(app);
        break;
    case M_About:
        view_dispatcher_switch_to_view(app->vd, ViewAbout);
        break;
    default:
        break;
    }
}

// ---- navigation ----------------------------------------------------------

static uint32_t nav_to_submenu(void* context) {
    UNUSED(context);
    return ViewSubmenu;
}

static uint32_t nav_to_builder(void* context) {
    UNUSED(context);
    return ViewBuilder;
}

static uint32_t nav_to_list(void* context) {
    UNUSED(context);
    return ViewListEdit;
}

static uint32_t nav_exit(void* context) {
    UNUSED(context);
    return VIEW_NONE;
}

static bool nav_event_cb(void* context) {
    UNUSED(context);
    return false;
}

// ---- lifecycle -----------------------------------------------------------

static App* app_alloc(void) {
    App* app = malloc(sizeof(App));
    memset(app, 0, sizeof(App));

    app->gui = furi_record_open(RECORD_GUI);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->dialogs = furi_record_open(RECORD_DIALOGS);

    app->vd = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->vd, app);
    view_dispatcher_set_navigation_event_callback(app->vd, nav_event_cb);

    app->submenu = submenu_alloc();
    app->builder = submenu_alloc();
    app->list_menu = submenu_alloc();
    app->text_input = text_input_alloc();
    app->popup = popup_alloc();
    app->about = text_box_alloc();
    app->confirm = dialog_ex_alloc();
    app->confirm_del = dialog_ex_alloc();
    text_box_set_font(app->about, TextBoxFontText);
    text_box_set_text(app->about, ABOUT_TEXT);

    view_set_previous_callback(submenu_get_view(app->submenu), nav_exit);
    view_set_previous_callback(submenu_get_view(app->builder), nav_to_submenu);
    view_set_previous_callback(submenu_get_view(app->list_menu), nav_to_submenu);
    view_set_previous_callback(text_input_get_view(app->text_input), nav_to_builder);
    view_set_previous_callback(popup_get_view(app->popup), nav_to_submenu);
    view_set_previous_callback(text_box_get_view(app->about), nav_to_submenu);
    view_set_previous_callback(dialog_ex_get_view(app->confirm), nav_to_list);
    view_set_previous_callback(dialog_ex_get_view(app->confirm_del), nav_to_submenu);

    view_dispatcher_add_view(app->vd, ViewSubmenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->vd, ViewBuilder, submenu_get_view(app->builder));
    view_dispatcher_add_view(app->vd, ViewListEdit, submenu_get_view(app->list_menu));
    view_dispatcher_add_view(app->vd, ViewTextInput, text_input_get_view(app->text_input));
    view_dispatcher_add_view(app->vd, ViewPopup, popup_get_view(app->popup));
    view_dispatcher_add_view(app->vd, ViewAbout, text_box_get_view(app->about));
    view_dispatcher_add_view(app->vd, ViewConfirm, dialog_ex_get_view(app->confirm));
    view_dispatcher_add_view(app->vd, ViewConfirmDel, dialog_ex_get_view(app->confirm_del));

    // Start with the last working list loaded (so Transmit works right away)
    load_list(app, SAVE_FILE, true);
    rebuild_submenu(app);

    app->serial = furi_hal_serial_control_acquire(momentum_settings.uart_esp_channel);
    if(app->serial) {
        furi_hal_serial_init(app->serial, BAUDRATE);
        furi_hal_serial_async_rx_start(app->serial, beacon_rx_cb, app, false);
    }

    view_dispatcher_attach_to_gui(app->vd, app->gui, ViewDispatcherTypeFullscreen);
    return app;
}

static void app_free(App* app) {
    if(app->serial) {
        // leave the board doing whatever it was told; just release the UART
        furi_hal_serial_async_rx_stop(app->serial);
        furi_hal_serial_deinit(app->serial);
        furi_hal_serial_control_release(app->serial);
        app->serial = NULL;
    }

    view_dispatcher_remove_view(app->vd, ViewSubmenu);
    view_dispatcher_remove_view(app->vd, ViewBuilder);
    view_dispatcher_remove_view(app->vd, ViewListEdit);
    view_dispatcher_remove_view(app->vd, ViewTextInput);
    view_dispatcher_remove_view(app->vd, ViewPopup);
    view_dispatcher_remove_view(app->vd, ViewAbout);
    view_dispatcher_remove_view(app->vd, ViewConfirm);
    view_dispatcher_remove_view(app->vd, ViewConfirmDel);
    submenu_free(app->submenu);
    submenu_free(app->builder);
    submenu_free(app->list_menu);
    text_input_free(app->text_input);
    popup_free(app->popup);
    text_box_free(app->about);
    dialog_ex_free(app->confirm);
    dialog_ex_free(app->confirm_del);
    view_dispatcher_free(app->vd);

    ssids_free(app);

    furi_record_close(RECORD_DIALOGS);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_GUI);
    free(app);
}

int32_t beacon_spam_app(void* p) {
    UNUSED(p);

    // Disable Momentum's expansion-module service so it doesn't hold the GPIO
    // UART, and power the board over OTG (5V) - same as the Marauder companion.
    Expansion* expansion = furi_record_open(RECORD_EXPANSION);
    expansion_disable(expansion);

    uint8_t attempts = 0;
    bool otg_was_enabled = furi_hal_power_is_otg_enabled();
    while(!furi_hal_power_is_otg_enabled() && attempts++ < 5) {
        furi_hal_power_enable_otg();
        furi_delay_ms(10);
    }
    furi_delay_ms(200);

    App* app = app_alloc();

    // Wake the board (Marauder expects a couple of bytes to kick its CLI)
    for(int i = 0; i < 2; i++) {
        furi_delay_ms(500);
        beacon_send(app, "w");
    }

    view_dispatcher_switch_to_view(app->vd, ViewSubmenu);
    view_dispatcher_run(app->vd);
    app_free(app);

    if(furi_hal_power_is_otg_enabled() && !otg_was_enabled) {
        furi_hal_power_disable_otg();
    }
    expansion_enable(expansion);
    furi_record_close(RECORD_EXPANSION);

    return 0;
}

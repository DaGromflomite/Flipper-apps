#pragma once

#include <gui/gui.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_input.h>
#include <gui/modules/popup.h>
#include <dialogs/dialogs.h>

#include <storage/storage.h>
#include <notification/notification_messages.h>

#include "views/action_menu.h"
#include "views/ir_remote_view.h"
#include "item.h"

#define QUAC_NAME "Quac!"
#define QUAC_ABOUT                                    \
    "Quick Action remote control\nv" FAP_VERSION "\n" \
    "github.com/rdefeo/quac"
#define TAG "Quac" // log statement id

// Location of our actions and folders
#define QUAC_SETTINGS_FILENAME ".quac.conf"
#define QUAC_SETTINGS_PATH     APP_DATA_PATH(QUAC_SETTINGS_FILENAME)

typedef enum {
    QUAC_APP_PORTRAIT,
    QUAC_APP_LANDSCAPE
} QuacAppLayout;

typedef struct App {
    SceneManager* scene_manager;
    ViewDispatcher* view_dispatcher;

    ActionMenu* action_menu;
    VariableItemList* vil_settings;
    DialogsApp* dialog;
    Submenu* sub_menu;
    TextInput* text_input;
    Popup* popup;
    IRRemoteView* ir_remote_view;

    Storage* storage;
    NotificationApp* notifications;

    ItemsView* items_view;
    int depth;
    int selected_item;
    int restore_selection; // if >=0, items scene restores cursor here once (used by reorder)

    FuriString* temp_str; // used for renames/etc
    char temp_cstr[MAX_NAME_LEN]; // used for renames/etc
    uint32_t temp_u32;

    // IR Remote scene state
    FuriString* ir_remote_path; // resolved .ir file to open as a remote
    FuriString* ir_remote_src; // source item path (.ql/.ir) — where the order sidecar lives
    FuriString* ir_remote_title; // display name for the remote header
    FuriString** ir_remote_names; // command labels in FILE order (owned while scene active)
    FuriString** ir_remote_display; // command labels in DISPLAY order (owned array, borrowed strs)
    uint32_t* ir_remote_order; // display position -> file command index (owned)
    size_t ir_remote_count;
    bool ir_remote_folder_mode; // true = remote built from a folder of .ir files
    FuriString** ir_remote_paths; // folder mode: one .ir file path per button (owned)

    struct {
        QuacAppLayout layout; // Defaults to Portrait
        bool show_icons; // Defaults to True
        bool show_headers; // Defaults to True
        uint32_t subghz_duration; // Defaults to 1500 ms
        uint32_t rfid_duration; // Defaults to 2500 ms
        uint32_t nfc_duration; // Defaults to 1000 ms
        uint32_t ibutton_duration; // Defaults to 1000 ms
        uint32_t picopass_duration; // Defaults to 1000 ms (used on tap & as playlist default)
        bool ir_use_ext_module; // Defaults to False
        bool show_hidden; // Defaults to False
    } settings;

} App;

App* app_alloc();
void app_free(App* app);

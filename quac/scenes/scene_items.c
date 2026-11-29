#include <furi.h>

#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <gui/modules/dialog_ex.h>

#include <notification/notification_messages.h>

#include "quac.h"
#include "scenes.h"
#include "scene_items.h"
#include "../actions/action.h"
#include "../views/action_menu.h"

#include <lib/toolbox/path.h>

static const ActionMenuItemType ItemToMenuItem[] = {
    [Item_SubGhz] = ActionMenuItemTypeSubGHz,
    [Item_RFID] = ActionMenuItemTypeRFID,
    [Item_IR] = ActionMenuItemTypeIR,
    [Item_NFC] = ActionMenuItemTypeNFC,
    [Item_iButton] = ActionMenuItemTypeiButton,
    [Item_Picopass] = ActionMenuItemTypePicopass,
    [Item_Playlist] = ActionMenuItemTypePlaylist,
    [Item_Group] = ActionMenuItemTypeGroup,
    [Item_Settings] = ActionMenuItemTypeSettings,
    [Item_Unknown] = ActionMenuItemTypeUnknown,
};

void scene_items_item_callback(void* context, int32_t index, InputType type) {
    App* app = context;

    // FURI_LOG_I(TAG, "scene_items callback, type == %s", input_get_type_name(type));

    if(type == InputTypeShort) {
        app->selected_item = index;
        view_dispatcher_send_custom_event(app->view_dispatcher, Event_ButtonPressed);
    } else if(type == InputTypeLong) {
        app->selected_item = index;
        view_dispatcher_send_custom_event(app->view_dispatcher, Event_ButtonPressedLong);
    } else {
        // do nothing
    }
}

// For each scene, implement handler callbacks
void scene_items_on_enter(void* context) {
    App* app = context;

    ActionMenu* menu = app->action_menu;
    action_menu_reset(menu);
    if(app->settings.layout == QUAC_APP_LANDSCAPE)
        action_menu_set_layout(menu, ActionMenuLayoutLandscape);
    else
        action_menu_set_layout(menu, ActionMenuLayoutPortrait);
    action_menu_set_show_icons(menu, app->settings.show_icons);
    action_menu_set_show_headers(menu, app->settings.show_headers);

    ItemsView* items_view = app->items_view;
    FURI_LOG_I(
        TAG, "Generating scene: [depth=%d] %s", app->depth, furi_string_get_cstr(items_view->path));

    action_menu_set_header(menu, furi_string_get_cstr(items_view->name));

    size_t item_view_size = ItemArray_size(items_view->items);
    if(item_view_size > 0) {
        ItemArray_it_t iter;
        int32_t index = 0;
        for(ItemArray_it(iter, items_view->items); !ItemArray_end_p(iter);
            ItemArray_next(iter), ++index) {
            const Item* item = ItemArray_cref(iter);
            const char* label = furi_string_get_cstr(item->name);
            ActionMenuItemType type = ItemToMenuItem[item->type];
            ActionMenuItem* menu_item =
                action_menu_add_item(menu, label, index, scene_items_item_callback, type, app);
            action_menu_item_set_link(menu_item, item->is_link);
        }
    } else {
        FURI_LOG_W(TAG, "No items for: %s", furi_string_get_cstr(items_view->path));
        // Add a bogus item - this lets the user still access the Action menu to import, etc
        action_menu_add_item(
            menu,
            "<Empty, Hold Right>",
            EMPTY_ACTION_INDEX,
            scene_items_item_callback,
            ActionMenuItemTypeGroup,
            app);
    }

    // Always add the "Settings" item at the end of our list - but only at top level!
    if(app->depth == 0) {
        action_menu_add_item(
            menu,
            "Settings",
            item_view_size, // last item!
            scene_items_item_callback,
            ActionMenuItemTypeSettings,
            app);
    }

    // Restore cursor to a specific item once (e.g. after a reorder move)
    if(app->restore_selection >= 0) {
        action_menu_set_selected_item(menu, (uint32_t)app->restore_selection);
        app->restore_selection = -1;
    }

    view_dispatcher_switch_to_view(app->view_dispatcher, QView_ActionMenu);
}
// If the selected item is a multi-command .ir (possibly a .ql link to one),
// open it as an on-screen remote instead of transmitting the first command.
// Returns true if the IR remote scene was opened.
static bool scene_items_try_open_ir_remote(App* app, Item* item) {
    if(strcmp(item->ext, ".ir") != 0) return false;

    FuriString* real = furi_string_alloc();
    FuriString* err2 = furi_string_alloc();
    bool opened = false;

    if(item->is_link) {
        action_ql_resolve(app, item->path, real, err2);
    } else {
        furi_string_set(real, item->path);
    }

    if(!furi_string_size(err2) && action_ir_count_signals(app, real) > 1) {
        app->ir_remote_folder_mode = false; // single-file mode
        furi_string_set(app->ir_remote_path, real); // resolved .ir to read signals from
        furi_string_set(app->ir_remote_src, item->path); // .ql/.ir item — order sidecar lives here
        furi_string_set(app->ir_remote_title, item->name);
        item_prettify_name(app->ir_remote_title);
        scene_manager_next_scene(app->scene_manager, QScene_ActionIRRemote);
        opened = true;
    }

    furi_string_free(real);
    furi_string_free(err2);
    return opened;
}

bool scene_items_on_event(void* context, SceneManagerEvent event) {
    App* app = context;
    bool consumed = false;

    switch(event.type) {
    case SceneManagerEventTypeCustom:
        if(event.event == Event_ButtonPressed && app->selected_item != EMPTY_ACTION_INDEX) {
            consumed = true;
            // FURI_LOG_I(TAG, "button pressed is %d", app->selected_item);
            if(app->selected_item < (int)ItemArray_size(app->items_view->items)) {
                Item* item = ItemArray_get(app->items_view->items, app->selected_item);
                if(item->type == Item_Group) {
                    // A folder marked with a hidden ".remote" file opens as an IR remote
                    FuriString* marker = furi_string_alloc_printf(
                        "%s/.remote", furi_string_get_cstr(item->path));
                    bool is_remote =
                        storage_file_exists(app->storage, furi_string_get_cstr(marker));
                    furi_string_free(marker);

                    if(is_remote) {
                        app->ir_remote_folder_mode = true;
                        furi_string_set(app->ir_remote_path, item->path);
                        furi_string_set(app->ir_remote_src, item->path);
                        furi_string_set(app->ir_remote_title, item->name);
                        scene_manager_next_scene(app->scene_manager, QScene_ActionIRRemote);
                    } else {
                        app->depth++;
                        ItemsView* new_items = item_get_items_view_from_path(app, item->path);
                        item_items_view_free(app->items_view);
                        app->items_view = new_items;
                        scene_manager_next_scene(app->scene_manager, QScene_Items);
                    }
                } else {
                    FURI_LOG_I(
                        TAG, "Initiating item action: %s", furi_string_get_cstr(item->name));

                    // Multi-command .ir (or a .ql link to one) opens as a remote
                    if(scene_items_try_open_ir_remote(app, item)) {
                        // IR remote scene opened; nothing to transmit here
                    } else {
                        // LED goes blinky blinky
                        notification_message(app->notifications, &sequence_blink_start_blue);

                        // Prepare error string for action calls
                        FuriString* error;
                        error = furi_string_alloc();

                        action_tx(app, item, error);

                        if(furi_string_size(error)) {
                            FURI_LOG_E(TAG, "%s", furi_string_get_cstr(error));
                            // Fire up the LED and vibrate!
                            notification_message(app->notifications, &sequence_error);
                        }

                        furi_string_free(error);

                        // Turn off LED light
                        notification_message(app->notifications, &sequence_blink_stop);
                    }
                }
            } else {
                // FURI_LOG_I(TAG, "Selected Settings!");
                // TODO: Do we need to free this current items_view??
                scene_manager_next_scene(app->scene_manager, QScene_Settings);
            }
        } else if(event.event == Event_ButtonPressedLong) {
            if(app->selected_item < (int)ItemArray_size(app->items_view->items)) {
                consumed = true;
                scene_manager_next_scene(app->scene_manager, QScene_ActionSettings);
            }
        }
        break;
    case SceneManagerEventTypeBack:
        // FURI_LOG_I(TAG, "Back button pressed!");
        consumed = false; // Ensure Back event continues to propagate
        if(app->depth > 0) {
            // take our current ItemsView path, and go back up a level
            FuriString* parent_path;
            parent_path = furi_string_alloc();
            path_extract_dirname(furi_string_get_cstr(app->items_view->path), parent_path);

            app->depth--;
            ItemsView* new_items = item_get_items_view_from_path(app, parent_path);
            item_items_view_free(app->items_view);
            app->items_view = new_items;

            furi_string_free(parent_path);
        } else {
            // FURI_LOG_I(TAG, "At the root level!");
        }
        break;
    default:
        FURI_LOG_I(TAG, "Custom event not handled");
        break;
    }
    // FURI_LOG_I(TAG, "Generic event not handled");
    return consumed;
}

void scene_items_on_exit(void* context) {
    App* app = context;
    ActionMenu* menu = app->action_menu;
    action_menu_reset(menu);
}

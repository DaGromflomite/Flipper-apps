#include <furi.h>

#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <gui/modules/submenu.h>
#include <lib/toolbox/path.h>

#include "quac.h"
#include "scenes.h"
#include "scene_action_settings.h"
#include "../actions/action.h"
#include "quac_icons.h"

// Define different settings per Action
typedef enum {
    ActionSettingsRename, // Rename file or folder
    ActionSettingsDelete, // Delete file or folder on SDcard
    ActionSettingsImport, // Copy a remote file into "current" folder
    ActionSettingsImportLink, // Create a link to a remote file into "current" folder
    ActionSettingsCreateGroup, // Create new empty folder in "current" folder
    ActionSettingsCreatePlaylist, // Turn this folder into a playlist
    ActionSettingsAddToPlaylist, // Append a remote file to this playlist
    ActionSettingsMoveUp, // Move selected item one position earlier
    ActionSettingsMoveDown, // Move selected item one position later
    ActionSettingsOpenAsRemote, // Mark a folder as a remote (persists) + open it as one
    ActionSettingsBrowseFolder, // Un-mark a remote folder so OK browses its files again
} ActionSettingsIndex;

// Strip a leading "DD_" numeric sort prefix from a filename, if present.
static const char* scene_action_strip_prefix(const char* name) {
    if(name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9' && name[2] == '_') {
        return name + 3;
    }
    return name;
}

// Reorder the selected item within its folder by rewriting 2-digit sort prefixes
// on every sibling. dir = -1 moves earlier, +1 moves later. Returns true on success.
static bool scene_action_reorder(App* app, int dir) {
    ItemsView* iv = app->items_view;
    size_t n = ItemArray_size(iv->items);
    int sel = app->selected_item;
    if(sel < 0 || (size_t)sel >= n) return false;
    int tgt = sel + dir;
    if(tgt < 0 || tgt >= (int)n) return false; // already at an edge

    FuriString* dir_path = furi_string_alloc();
    path_extract_dirname(
        furi_string_get_cstr(ItemArray_get(iv->items, 0)->path), dir_path);

    // Capture each sibling's prefix-stripped basename, in current display order
    FuriString** base = malloc(sizeof(FuriString*) * n);
    FuriString** oldp = malloc(sizeof(FuriString*) * n);
    for(size_t i = 0; i < n; i++) {
        Item* it = ItemArray_get(iv->items, i);
        oldp[i] = furi_string_alloc_set(it->path);
        FuriString* fn = furi_string_alloc();
        path_extract_filename(it->path, fn, false); // full name incl ext/.ql
        base[i] = furi_string_alloc_set_str(scene_action_strip_prefix(furi_string_get_cstr(fn)));
        furi_string_free(fn);
    }

    // Desired order: identity with sel and tgt swapped
    size_t* ord = malloc(sizeof(size_t) * n);
    for(size_t i = 0; i < n; i++) ord[i] = i;
    size_t tmp = ord[sel];
    ord[sel] = ord[tgt];
    ord[tgt] = tmp;

    bool ok = true;

    // Phase 1: move everything to a hidden temp name so finals can't collide
    for(size_t i = 0; i < n; i++) {
        FuriString* tp = furi_string_alloc_printf(
            "%s/.__ro_%u_%s",
            furi_string_get_cstr(dir_path),
            (unsigned)i,
            furi_string_get_cstr(base[i]));
        if(storage_common_rename(
               app->storage, furi_string_get_cstr(oldp[i]), furi_string_get_cstr(tp)) != FSE_OK) {
            ok = false;
        }
        furi_string_set(oldp[i], tp); // now the temp path
        furi_string_free(tp);
    }

    // Phase 2: temp -> "PP_base" in desired order
    for(size_t p = 0; p < n; p++) {
        size_t src = ord[p];
        FuriString* np = furi_string_alloc_printf(
            "%s/%02u_%s",
            furi_string_get_cstr(dir_path),
            (unsigned)p,
            furi_string_get_cstr(base[src]));
        if(storage_common_rename(
               app->storage, furi_string_get_cstr(oldp[src]), furi_string_get_cstr(np)) !=
           FSE_OK) {
            ok = false;
        }
        furi_string_free(np);
    }

    // Reload the folder and keep the cursor on the moved item (now at tgt)
    ItemsView* new_items = item_get_items_view_from_path(app, dir_path);
    item_items_view_free(app->items_view);
    app->items_view = new_items;
    app->restore_selection = tgt;

    for(size_t i = 0; i < n; i++) {
        furi_string_free(base[i]);
        furi_string_free(oldp[i]);
    }
    free(base);
    free(oldp);
    free(ord);
    furi_string_free(dir_path);
    return ok;
}

// Delete the file of the currently selected item
// Update items_view list before returning so that UI is updated and correct
bool scene_action_settings_delete(App* app) {
    bool success = false;
    Item* item = ItemArray_get(app->items_view->items, app->selected_item);

    DialogMessage* dialog = dialog_message_alloc();
    dialog_message_set_header(dialog, "Delete?", 64, 0, AlignCenter, AlignTop);
    FuriString* text = furi_string_alloc();
    const char* confirm_msg =
        (item->type == Item_Group) ? "Delete folder & ALL contents?" : "Are you sure?";
    furi_string_printf(text, "%s\n\n%s", furi_string_get_cstr(item->name), confirm_msg);
    dialog_message_set_text(dialog, furi_string_get_cstr(text), 64, 18, AlignCenter, AlignTop);
    dialog_message_set_buttons(dialog, "Cancel", NULL, "OK");
    DialogMessageButton button = dialog_message_show(app->dialog, dialog);

    if(button == DialogMessageButtonRight) {
        FuriString* current_path = furi_string_alloc();
        path_extract_dirname(furi_string_get_cstr(item->path), current_path);

        bool removed;
        if(item->type == Item_Group) {
            // Folders may hold files/subfolders: remove the whole tree
            removed =
                storage_simply_remove_recursive(app->storage, furi_string_get_cstr(item->path));
        } else {
            removed =
                (storage_common_remove(app->storage, furi_string_get_cstr(item->path)) == FSE_OK);
        }
        if(removed) {
            success = true;
            FURI_LOG_I(TAG, "Deleted: %s", furi_string_get_cstr(item->path));
        } else {
            FURI_LOG_E(TAG, "Delete failed: %s", furi_string_get_cstr(item->path));
            dialog_message_show_storage_error(app->dialog, "Delete failed!");
        }

        furi_string_free(current_path);
    } else {
        // FURI_LOG_I(TAG, "Used cancelled Delete");
    }

    furi_string_free(text);
    dialog_message_free(dialog);
    return success;
}

static bool scene_action_settings_import_file_browser_callback(
    FuriString* path,
    void* context,
    uint8_t** icon,
    FuriString* item_name) {
    UNUSED(context);
    UNUSED(item_name);
    char ext[MAX_EXT_LEN];
    path_extract_extension(path, ext, MAX_EXT_LEN);
    if(!strcmp(ext, ".sub")) {
        memcpy(*icon, icon_get_frame_data(&I_SubGHz_10px, 0), 32); // TODO: find the right size!
    } else if(!strcmp(ext, ".rfid")) {
        memcpy(*icon, icon_get_frame_data(&I_RFID_10px, 0), 32);
    } else if(!strcmp(ext, ".ir")) {
        memcpy(*icon, icon_get_frame_data(&I_IR_10px, 0), 32);
    } else if(!strcmp(ext, ".nfc")) {
        memcpy(*icon, icon_get_frame_data(&I_NFC_10px, 0), 32);
    } else if(!strcmp(ext, ".ibtn")) {
        memcpy(*icon, icon_get_frame_data(&I_iButton_10px, 0), 32);
    } else if(!strcmp(ext, ".picopass")) {
        memcpy(*icon, icon_get_frame_data(&I_Picopass_10px, 0), 32);
    } else if(!strcmp(ext, ".qpl")) {
        memcpy(*icon, icon_get_frame_data(&I_Playlist_10px, 0), 32);
    } else {
        return false;
    }
    return true;
}

// Ask user for file to import from elsewhere on the SD card
FuriString* scene_action_get_file_to_import_alloc(App* app) {
    // Setup our file browser options
    DialogsFileBrowserOptions fb_options;
    dialog_file_browser_set_basic_options(&fb_options, "", NULL);
    fb_options.base_path = STORAGE_EXT_PATH_PREFIX;
    fb_options.skip_assets = true;
    furi_string_set_str(app->temp_str, fb_options.base_path);
    fb_options.item_loader_callback = scene_action_settings_import_file_browser_callback;
    fb_options.item_loader_context = app;

    FuriString* full_path = NULL;
    if(dialog_file_browser_show(app->dialog, app->temp_str, app->temp_str, &fb_options)) {
        full_path = furi_string_alloc_set(app->temp_str);
    }
    return full_path;
}

// Import a file from elsewhere on the SD card
// Update items_view list before returning so that UI is updated and correct
bool scene_action_settings_import(App* app) {
    bool success = false;
    FuriString* current_path = furi_string_alloc();
    if(app->selected_item != EMPTY_ACTION_INDEX) {
        Item* item = ItemArray_get(app->items_view->items, app->selected_item);
        path_extract_dirname(furi_string_get_cstr(item->path), current_path);
    } else {
        furi_string_set(current_path, app->items_view->path);
    }

    // Setup our file browser options
    DialogsFileBrowserOptions fb_options;
    dialog_file_browser_set_basic_options(&fb_options, "", NULL);
    fb_options.base_path = furi_string_get_cstr(current_path);
    fb_options.skip_assets = true;
    furi_string_set_str(app->temp_str, fb_options.base_path);
    fb_options.item_loader_callback = scene_action_settings_import_file_browser_callback;
    fb_options.item_loader_context = app;

    if(dialog_file_browser_show(app->dialog, app->temp_str, app->temp_str, &fb_options)) {
        // FURI_LOG_I(TAG, "Selected file is %s", furi_string_get_cstr(app->temp_str));
        FuriString* file_name = furi_string_alloc();
        path_extract_filename(app->temp_str, file_name, false);
        // FURI_LOG_I(TAG, "Importing file %s", furi_string_get_cstr(file_name));
        FuriString* full_path;
        full_path = furi_string_alloc_printf(
            "%s/%s", furi_string_get_cstr(current_path), furi_string_get_cstr(file_name));
        // FURI_LOG_I(TAG, "New path is %s", furi_string_get_cstr(full_path));

        FS_Error fs_result = storage_common_copy(
            app->storage, furi_string_get_cstr(app->temp_str), furi_string_get_cstr(full_path));
        if(fs_result == FSE_OK) {
            success = true;
            // FURI_LOG_I(TAG, "File copied / updating items view list");
            // ItemsView* new_items = item_get_items_view_from_path(app, current_path);
            // item_items_view_free(app->items_view);
            // app->items_view = new_items;
        } else {
            FURI_LOG_E(TAG, "File copy failed! %s", filesystem_api_error_get_desc(fs_result));
            FuriString* error_msg = furi_string_alloc_printf(
                "File copy failed!\nError: %s", filesystem_api_error_get_desc(fs_result));
            dialog_message_show_storage_error(app->dialog, furi_string_get_cstr(error_msg));
            furi_string_free(error_msg);
        }
        furi_string_free(file_name);
        furi_string_free(full_path);
    } else {
        // FURI_LOG_I(TAG, "User cancelled");
    }

    furi_string_free(current_path);
    return success;
}

// Prompt user for the name of the new Group
// Update items_view list before returning so that UI is updated and correct
bool scene_action_settings_create_group(App* app) {
    UNUSED(app);
    return false;
}

void scene_action_settings_callback(void* context, uint32_t index) {
    App* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

void scene_action_settings_on_enter(void* context) {
    App* app = context;

    Submenu* menu = app->sub_menu;
    submenu_reset(menu);

    if(app->selected_item >= 0) {
        Item* item = ItemArray_get(app->items_view->items, app->selected_item);
        submenu_set_header(menu, furi_string_get_cstr(item->name));

        submenu_add_item(
            menu, "Rename", ActionSettingsRename, scene_action_settings_callback, app);
        submenu_add_item(
            menu, "Delete", ActionSettingsDelete, scene_action_settings_callback, app);
        if(item->type == Item_Group) {
            FuriString* marker =
                furi_string_alloc_printf("%s/.remote", furi_string_get_cstr(item->path));
            bool marked = storage_file_exists(app->storage, furi_string_get_cstr(marker));
            furi_string_free(marker);
            if(marked) {
                submenu_add_item(
                    menu,
                    "Browse Files",
                    ActionSettingsBrowseFolder,
                    scene_action_settings_callback,
                    app);
            } else {
                submenu_add_item(
                    menu,
                    "Open as Remote",
                    ActionSettingsOpenAsRemote,
                    scene_action_settings_callback,
                    app);
            }
        }
        size_t n_items = ItemArray_size(app->items_view->items);
        if(app->selected_item > 0) {
            submenu_add_item(
                menu, "Move Up", ActionSettingsMoveUp, scene_action_settings_callback, app);
        }
        if((size_t)app->selected_item + 1 < n_items) {
            submenu_add_item(
                menu, "Move Down", ActionSettingsMoveDown, scene_action_settings_callback, app);
        }
        submenu_add_item(
            menu, "Add to Playlist", ActionSettingsAddToPlaylist, scene_action_settings_callback, app);
    } else {
        submenu_set_header(menu, furi_string_get_cstr(app->items_view->name));
    }

    submenu_add_item(
        menu, "Import Here", ActionSettingsImport, scene_action_settings_callback, app);
    submenu_add_item(
        menu, "Import Link Here", ActionSettingsImportLink, scene_action_settings_callback, app);
    submenu_add_item(
        menu, "Create Group", ActionSettingsCreateGroup, scene_action_settings_callback, app);
    submenu_add_item(
        menu, "Create Playlist", ActionSettingsCreatePlaylist, scene_action_settings_callback, app);

    view_dispatcher_switch_to_view(app->view_dispatcher, QView_SubMenu);
}

bool scene_action_settings_on_event(void* context, SceneManagerEvent event) {
    App* app = context;
    bool consumed = false;
    if(event.type == SceneManagerEventTypeCustom) {
        switch(event.event) {
        case ActionSettingsRename:
            consumed = true;
            scene_manager_next_scene(app->scene_manager, QScene_ActionRename);
            break;
        case ActionSettingsDelete:
            consumed = true;
            if(scene_action_settings_delete(app)) {
                scene_manager_previous_scene(app->scene_manager);
            }
            break;
        case ActionSettingsImport: {
            consumed = true;
            // get the filename to import
            FuriString* import_file = scene_action_get_file_to_import_alloc(app);
            if(import_file) {
                FURI_LOG_I(TAG, "Importing %s", furi_string_get_cstr(import_file));
                // if it's a .ir file, switch to a scene that lets user pick the command from the file
                // only if there's more than one command in the file. then copy that relevant chunk
                // to the local directory
                char ext[MAX_EXT_LEN] = {0};

                path_extract_extension(import_file, ext, MAX_EXT_LEN);
                if(!strcmp(ext, ".ir")) {
                    FURI_LOG_I(TAG, "Loading ir file %s", furi_string_get_cstr(app->temp_str));
                    // load scene that takes filename and lists all commands
                    // the scene should write the new file, eh?
                    scene_manager_next_scene(app->scene_manager, QScene_ActionIRList);
                } else {
                    // just copy the file here
                    FuriString* current_path = furi_string_alloc();
                    if(app->selected_item != EMPTY_ACTION_INDEX) {
                        Item* item = ItemArray_get(app->items_view->items, app->selected_item);
                        path_extract_dirname(furi_string_get_cstr(item->path), current_path);
                    } else {
                        furi_string_set(current_path, app->items_view->path);
                    }
                    // TODO: this should be a method
                    FuriString* file_name = furi_string_alloc();
                    path_extract_filename(import_file, file_name, false);
                    // FURI_LOG_I(TAG, "Importing file %s", furi_string_get_cstr(file_name));
                    FuriString* full_path;
                    full_path = furi_string_alloc_printf(
                        "%s/%s",
                        furi_string_get_cstr(current_path),
                        furi_string_get_cstr(file_name));
                    // FURI_LOG_I(TAG, "New path is %s", furi_string_get_cstr(full_path));

                    FURI_LOG_I(
                        TAG,
                        "Copy: %s to %s",
                        furi_string_get_cstr(import_file),
                        furi_string_get_cstr(full_path));
                    FS_Error fs_result = storage_common_copy(
                        app->storage,
                        furi_string_get_cstr(import_file),
                        furi_string_get_cstr(full_path));
                    if(fs_result != FSE_OK) {
                        FURI_LOG_E(
                            TAG, "Copy file failed! %s", filesystem_api_error_get_desc(fs_result));
                        FuriString* error_msg = furi_string_alloc_printf(
                            "Copy failed!\nError: %s", filesystem_api_error_get_desc(fs_result));
                        dialog_message_show_storage_error(
                            app->dialog, furi_string_get_cstr(error_msg));
                        furi_string_free(error_msg);
                    }
                    furi_string_free(file_name);
                    furi_string_free(full_path);
                }
                furi_string_free(import_file);
            } else {
                scene_manager_previous_scene(app->scene_manager);
            }

            // if(scene_action_settings_import(app)) {
            //     scene_manager_previous_scene(app->scene_manager);
            // }
        } break;
        case ActionSettingsImportLink: {
            consumed = true;
            // get the filename to import as a link
            FuriString* import_file = scene_action_get_file_to_import_alloc(app);
            if(import_file) {
                FURI_LOG_I(TAG, "Importing as link %s", furi_string_get_cstr(import_file));
                char ext[MAX_EXT_LEN] = {0};

                path_extract_extension(import_file, ext, MAX_EXT_LEN);
                // NOTE: IR files are now linkable as whole-remote links. A multi-command
                // .ir opens as an on-screen remote (QScene_ActionIRRemote); single-command
                // .ir still transmits directly. The link's own name is the display name,
                // so you can rename it in Quac without touching the real file.
                if(!strcmp(ext, ".ql")) {
                    FURI_LOG_E(TAG, "Can't import link file as a link!");
                    dialog_message_show_storage_error(
                        app->dialog, "Can't import link file as a link!");
                } else {
                    FuriString* current_path = furi_string_alloc();
                    if(app->selected_item != EMPTY_ACTION_INDEX) {
                        Item* item = ItemArray_get(app->items_view->items, app->selected_item);
                        path_extract_dirname(furi_string_get_cstr(item->path), current_path);
                    } else {
                        furi_string_set(current_path, app->items_view->path);
                    }
                    FuriString* file_name = furi_string_alloc();
                    path_extract_filename(import_file, file_name, false);

                    FuriString* full_path;
                    full_path = furi_string_alloc_printf(
                        "%s/%s.ql", // path/filename.ext.ql
                        furi_string_get_cstr(current_path),
                        furi_string_get_cstr(file_name));
                    FURI_LOG_I(
                        TAG,
                        "Copy as link: %s to %s",
                        furi_string_get_cstr(import_file),
                        furi_string_get_cstr(full_path));

                    File* file_link = storage_file_alloc(app->storage);
                    if(storage_file_open(
                           file_link,
                           furi_string_get_cstr(full_path),
                           FSAM_WRITE,
                           FSOM_CREATE_NEW)) {
                        const char* cimport_file = furi_string_get_cstr(import_file);
                        const unsigned int cimport_file_len = strlen(cimport_file);
                        size_t bytes_written =
                            storage_file_write(file_link, cimport_file, cimport_file_len);
                        if(bytes_written != cimport_file_len) {
                            FURI_LOG_E(
                                TAG,
                                "Copy as link failure: incorrect bytes written. Expected %d, wrote %d",
                                cimport_file_len,
                                bytes_written);
                        }
                    } else {
                        dialog_message_show_storage_error(app->dialog, "Error writing link file!");
                        FURI_LOG_E(
                            TAG,
                            "Copy file as link failed! File %s already exists",
                            furi_string_get_cstr(full_path));
                    }
                    storage_file_close(file_link);
                    storage_file_free(file_link);

                    furi_string_free(file_name);
                    furi_string_free(full_path);
                }
                furi_string_free(import_file);
            } else {
                scene_manager_previous_scene(app->scene_manager);
            }
        } break;
        case ActionSettingsCreateGroup:
            consumed = true;
            scene_manager_next_scene(app->scene_manager, QScene_ActionCreateGroup);
            break;
        case ActionSettingsMoveUp:
            consumed = true;
            scene_action_reorder(app, -1);
            scene_manager_search_and_switch_to_previous_scene(app->scene_manager, QScene_Items);
            break;
        case ActionSettingsMoveDown:
            consumed = true;
            scene_action_reorder(app, +1);
            scene_manager_search_and_switch_to_previous_scene(app->scene_manager, QScene_Items);
            break;
        case ActionSettingsOpenAsRemote: {
            consumed = true;
            if(app->selected_item >= 0 &&
               (size_t)app->selected_item < ItemArray_size(app->items_view->items)) {
                Item* item = ItemArray_get(app->items_view->items, app->selected_item);
                // Persist: mark the folder as a remote so opening it (OK) always does this
                FuriString* marker =
                    furi_string_alloc_printf("%s/.remote", furi_string_get_cstr(item->path));
                File* mf = storage_file_alloc(app->storage);
                if(storage_file_open(
                       mf, furi_string_get_cstr(marker), FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
                    storage_file_close(mf);
                }
                storage_file_free(mf);
                furi_string_free(marker);
                // Open it now
                app->ir_remote_folder_mode = true;
                furi_string_set(app->ir_remote_path, item->path);
                furi_string_set(app->ir_remote_src, item->path);
                furi_string_set(app->ir_remote_title, item->name);
                scene_manager_next_scene(app->scene_manager, QScene_ActionIRRemote);
            }
        } break;
        case ActionSettingsBrowseFolder: {
            consumed = true;
            if(app->selected_item >= 0 &&
               (size_t)app->selected_item < ItemArray_size(app->items_view->items)) {
                Item* item = ItemArray_get(app->items_view->items, app->selected_item);
                // Remove the remote marker, then navigate into the folder to browse files
                FuriString* marker =
                    furi_string_alloc_printf("%s/.remote", furi_string_get_cstr(item->path));
                storage_common_remove(app->storage, furi_string_get_cstr(marker));
                furi_string_free(marker);
                app->depth++;
                ItemsView* nv = item_get_items_view_from_path(app, item->path);
                item_items_view_free(app->items_view);
                app->items_view = nv;
                scene_manager_next_scene(app->scene_manager, QScene_Items);
            }
        } break;
        case ActionSettingsCreatePlaylist:
            consumed = true;
            scene_manager_next_scene(app->scene_manager, QScene_ActionCreatePlaylist);
            break;
        case ActionSettingsAddToPlaylist: {
            consumed = true;
            if(app->selected_item < 0 ||
               (size_t)app->selected_item >= ItemArray_size(app->items_view->items)) {
                scene_manager_previous_scene(app->scene_manager);
                break;
            }
            Item* item = ItemArray_get(app->items_view->items, app->selected_item);
            // Resolve the action's real path (follow a .ql link)
            FuriString* add_path = furi_string_alloc();
            FuriString* err = furi_string_alloc();
            if(item->is_link) {
                action_ql_resolve(app, item->path, add_path, err);
            } else {
                furi_string_set(add_path, item->path);
            }
            if(furi_string_size(err)) {
                dialog_message_show_storage_error(app->dialog, furi_string_get_cstr(err));
                furi_string_free(add_path);
                furi_string_free(err);
                break;
            }
            // Pick the target .qpl playlist to append to
            FuriString* target = scene_action_get_file_to_import_alloc(app);
            if(target && furi_string_size(target)) {
                char ext[MAX_EXT_LEN] = {0};
                path_extract_extension(target, ext, MAX_EXT_LEN);
                if(strcmp(ext, ".qpl") != 0) {
                    dialog_message_show_storage_error(
                        app->dialog, "Pick a .qpl playlist file");
                } else {
                    File* f = storage_file_alloc(app->storage);
                    if(storage_file_open(
                           f, furi_string_get_cstr(target), FSAM_WRITE, FSOM_OPEN_APPEND)) {
                        storage_file_write(
                            f,
                            furi_string_get_cstr(add_path),
                            furi_string_size(add_path));
                        storage_file_write(f, "\n", 1);
                        storage_file_close(f);
                        FURI_LOG_I(
                            TAG,
                            "Added %s to %s",
                            furi_string_get_cstr(add_path),
                            furi_string_get_cstr(target));
                    } else {
                        dialog_message_show_storage_error(app->dialog, "Add to Playlist failed!");
                    }
                    storage_file_free(f);
                }
            }
            if(target) furi_string_free(target);
            furi_string_free(add_path);
            furi_string_free(err);
        } break;
        }
    }

    return consumed;
}

void scene_action_settings_on_exit(void* context) {
    App* app = context;
    submenu_reset(app->sub_menu);

    // Rebuild our list on exit, to pick up any renames
    ItemsView* new_items = item_get_items_view_from_path(app, app->items_view->path);
    item_items_view_free(app->items_view);
    app->items_view = new_items;
}

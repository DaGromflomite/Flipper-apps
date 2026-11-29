#include <furi.h>

#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <gui/modules/text_input.h>
#include <storage/storage.h>

#include "quac.h"
#include "scenes.h"
#include "scene_action_create_playlist.h"
#include "../actions/action.h"

#include <lib/toolbox/path.h>

enum {
    SceneActionCreatePlaylistEvent,
};

void scene_action_create_playlist_callback(void* context) {
    App* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, SceneActionCreatePlaylistEvent);
}

void scene_action_create_playlist_on_enter(void* context) {
    App* app = context;
    TextInput* text = app->text_input;

    text_input_set_header_text(text, "Enter playlist name:");
    app->temp_cstr[0] = 0;
    text_input_set_result_callback(
        text, scene_action_create_playlist_callback, app, app->temp_cstr, MAX_NAME_LEN, false);

    view_dispatcher_switch_to_view(app->view_dispatcher, QView_TextInput);
}

bool scene_action_create_playlist_on_event(void* context, SceneManagerEvent event) {
    App* app = context;
    bool consumed = false;
    if(event.type == SceneManagerEventTypeCustom &&
       event.event == SceneActionCreatePlaylistEvent) {
        if(!strcmp(app->temp_cstr, "")) {
            return false;
        }

        // Folder to create the playlist in
        FuriString* current_path = furi_string_alloc();
        if(app->selected_item != EMPTY_ACTION_INDEX && app->selected_item >= 0 &&
           (size_t)app->selected_item < ItemArray_size(app->items_view->items)) {
            Item* item = ItemArray_get(app->items_view->items, app->selected_item);
            path_extract_dirname(furi_string_get_cstr(item->path), current_path);
        } else {
            furi_string_set(current_path, app->items_view->path);
        }

        FuriString* new_path = furi_string_alloc_printf(
            "%s/%s.qpl", furi_string_get_cstr(current_path), app->temp_cstr);

        File* f = storage_file_alloc(app->storage);
        if(storage_file_open(
               f, furi_string_get_cstr(new_path), FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
            FuriString* hdr = furi_string_alloc_printf(
                "# %s playlist\n# one action path per line, or: pause <ms>\n", app->temp_cstr);
            storage_file_write(f, furi_string_get_cstr(hdr), furi_string_size(hdr));
            furi_string_free(hdr);
            storage_file_close(f);
            FURI_LOG_I(TAG, "Created playlist %s", furi_string_get_cstr(new_path));

            ItemsView* new_items = item_get_items_view_from_path(app, current_path);
            item_items_view_free(app->items_view);
            app->items_view = new_items;
        } else {
            FURI_LOG_E(TAG, "Create Playlist failed");
            dialog_message_show_storage_error(app->dialog, "Create Playlist failed!");
        }
        storage_file_free(f);

        furi_string_free(current_path);
        furi_string_free(new_path);

        scene_manager_search_and_switch_to_previous_scene(app->scene_manager, QScene_Items);
        consumed = true;
    }
    return consumed;
}

void scene_action_create_playlist_on_exit(void* context) {
    App* app = context;
    text_input_reset(app->text_input);
}

/*!
 *  @file flipper-xremote/xremote_favorites.c
    @license This project is released under the GNU GPLv3 License
 *  @copyright (c) 2026 DaGromflomite (XRemote Plus addition)
 *
 * @brief Favorites menu: one-click access to saved remotes (XRemote Plus).
 *        "+ Add Remote" picks a .ir file and saves it to the favorites list,
 *        selecting a favorite opens that remote straight away.
 */

#include "xremote_favorites.h"
#include "xremote_control.h"

#define XREMOTE_FAV_ADD_INDEX 1000

typedef struct {
    XRemoteAppContext* app_ctx;
    XRemoteApp* control; /* remote currently opened from favorites */
} XRemoteFavoritesState;

static void xremote_favorites_menu_callback(void* context, uint32_t index);

static uint32_t xremote_favorites_exit_callback(void* context) {
    UNUSED(context);
    return XRemoteViewSubmenu;
}

static void xremote_favorites_state_clear_callback(void* context) {
    XRemoteFavoritesState* state = context;
    xremote_app_assert_void(state);

    if(state->control != NULL) xremote_app_free(state->control);
    state->app_ctx->fav_app = NULL;
    free(state);
}

static void xremote_favorites_menu_fill(XRemoteApp* app) {
    XRemoteFavorites* favs = app->app_ctx->favorites;

    submenu_set_header(app->submenu, "Favorites");
    xremote_app_submenu_add(
        app, "+ Add Remote", XREMOTE_FAV_ADD_INDEX, xremote_favorites_menu_callback);

    for(uint32_t i = 0; i < favs->count; i++) {
        xremote_app_submenu_add(
            app, furi_string_get_cstr(favs->names[i]), i, xremote_favorites_menu_callback);
    }
}

void xremote_favorites_menu_refresh(void* fav_app) {
    XRemoteApp* app = fav_app;
    xremote_app_assert_void(app);
    xremote_app_assert_void(app->submenu);

    /* Only called while another view (the remote) is on screen */
    submenu_reset(app->submenu);
    xremote_favorites_menu_fill(app);
}

static void xremote_favorites_add(XRemoteApp* app) {
    XRemoteAppContext* app_ctx = app->app_ctx;
    XRemoteFavorites* favs = app_ctx->favorites;

    /* Start the browser where the last remote was picked */
    FuriString* path = NULL;
    if(app_ctx->file_path != NULL) path = furi_string_alloc_set(app_ctx->file_path);

    if(xremote_app_browser_select_file(&path, XREMOTE_APP_EXTENSION)) {
        const char* file = furi_string_get_cstr(path);

        if(xremote_favorites_list_add(favs, file)) {
            xremote_favorites_list_store(favs);
            uint32_t index = favs->count - 1;

            /* Append only: safe to do from inside the submenu callback */
            xremote_app_submenu_add(
                app,
                furi_string_get_cstr(favs->names[index]),
                index,
                xremote_favorites_menu_callback);

            submenu_set_selected_item(app->submenu, index);
            xremote_app_context_notify_led(app_ctx);
        } else {
            /* Already a favorite (or list full): just highlight it */
            int32_t found = xremote_favorites_list_find(favs, file);
            if(found >= 0) submenu_set_selected_item(app->submenu, (uint32_t)found);
        }
    }

    if(path != NULL) furi_string_free(path);
}

static void xremote_favorites_menu_callback(void* context, uint32_t index) {
    furi_assert(context);
    XRemoteApp* app = context;
    XRemoteFavoritesState* state = app->context;
    XRemoteAppContext* app_ctx = app->app_ctx;

    if(index == XREMOTE_FAV_ADD_INDEX) {
        xremote_favorites_add(app);
        return;
    }

    XRemoteFavorites* favs = app_ctx->favorites;
    if(index >= favs->count) return;

    /* Close previously opened remote before opening another one */
    if(state->control != NULL) {
        xremote_app_free(state->control);
        state->control = NULL;
    }

    state->control = xremote_control_alloc_ex(
        app_ctx, furi_string_get_cstr(favs->paths[index]), XRemoteViewFavorites);

    if(state->control != NULL)
        xremote_control_open_page(state->control, app_ctx->last_page);
    else
        FURI_LOG_W(XREMOTE_APP_TAG, "failed to open favorite %lu", index);
}

XRemoteApp* xremote_favorites_alloc(XRemoteAppContext* app_ctx) {
    XRemoteApp* app = xremote_app_alloc(app_ctx);

    XRemoteFavoritesState* state = malloc(sizeof(XRemoteFavoritesState));
    state->app_ctx = app_ctx;
    state->control = NULL;

    xremote_app_set_user_context(app, state, xremote_favorites_state_clear_callback);
    xremote_app_submenu_alloc(app, XRemoteViewFavorites, xremote_favorites_exit_callback);
    xremote_favorites_menu_fill(app);

    app_ctx->fav_app = app;
    return app;
}

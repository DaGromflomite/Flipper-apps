/*!
 *  @file flipper-xremote/xremote_control.c
    @license This project is released under the GNU GPLv3 License
 *  @copyright (c) 2023 Sandro Kalatozishvili (s.kalatoz@gmail.com)
 *
 * @brief Remote controller application menu and view factory.
 *        Modified 2026-11-28 by DaGromflomite: favorites toggle + last remote/page memory (XRemote Plus).
 */

#include "xremote_control.h"
#include "xremote_edit.h"
#include "xremote_favorites.h"
#include "infrared/infrared_remote.h"

#include "views/xremote_general_view.h"
#include "views/xremote_control_view.h"
#include "views/xremote_navigation_view.h"
#include "views/xremote_player_view.h"
#include "views/xremote_custom_view.h"

#define XREMOTE_CONTROL_FAV_TOGGLE 200
#define XREMOTE_CONTROL_FAV_ADD    "Add to Favorites"
#define XREMOTE_CONTROL_FAV_REMOVE "Remove Favorite"

static uint32_t xremote_control_submenu_exit_callback(void* context) {
    UNUSED(context);
    return XRemoteViewSubmenu;
}

static uint32_t xremote_control_submenu_exit_fav_callback(void* context) {
    UNUSED(context);
    return XRemoteViewFavorites;
}

static uint32_t xremote_control_view_exit_callback(void* context) {
    UNUSED(context);
    return XRemoteViewIRSubmenu;
}

static void xremote_buttons_clear_callback(void* context) {
    xremote_app_assert_void(context);
    xremote_app_buttons_free((XRemoteAppButtons*)context);
}

static bool xremote_control_is_page(uint32_t index) {
    return index == XRemoteViewIRGeneral || index == XRemoteViewIRControl ||
           index == XRemoteViewIRNavigation || index == XRemoteViewIRPlayback ||
           index == XRemoteViewIRCustomPage;
}

static const char* xremote_control_fav_label(XRemoteAppContext* app_ctx) {
    const char* path = furi_string_get_cstr(app_ctx->file_path);
    bool is_fav = xremote_favorites_list_find(app_ctx->favorites, path) >= 0;
    return is_fav ? XREMOTE_CONTROL_FAV_REMOVE : XREMOTE_CONTROL_FAV_ADD;
}

static void xremote_control_toggle_favorite(XRemoteApp* app) {
    XRemoteAppContext* app_ctx = app->app_ctx;
    XRemoteFavorites* favs = app_ctx->favorites;
    const char* path = furi_string_get_cstr(app_ctx->file_path);

    int32_t index = xremote_favorites_list_find(favs, path);
    if(index >= 0)
        xremote_favorites_list_remove(favs, (uint32_t)index);
    else
        xremote_favorites_list_add(favs, path);

    xremote_favorites_list_store(favs);
    submenu_change_item_label(
        app->submenu, XREMOTE_CONTROL_FAV_TOGGLE, xremote_control_fav_label(app_ctx));

    /* Keep the favorites menu (if we were opened from it) in sync */
    if(app_ctx->fav_app != NULL) xremote_favorites_menu_refresh(app_ctx->fav_app);
    xremote_app_context_notify_led(app_ctx);
}

static void xremote_control_submenu_callback(void* context, uint32_t index) {
    furi_assert(context);
    XRemoteApp* app = context;

    if(index == XREMOTE_CONTROL_FAV_TOGGLE) {
        xremote_control_toggle_favorite(app);
        return;
    }

    /* Allocate new view based on selection */
    if(index == XRemoteViewIRGeneral)
        xremote_app_view_alloc(app, index, xremote_general_view_alloc);
    else if(index == XRemoteViewIRControl)
        xremote_app_view_alloc(app, index, xremote_control_view_alloc);
    else if(index == XRemoteViewIRNavigation)
        xremote_app_view_alloc(app, index, xremote_navigation_view_alloc);
    else if(index == XRemoteViewIRPlayback)
        xremote_app_view_alloc(app, index, xremote_player_view_alloc);
    else if(index == XRemoteViewIRCustomPage)
        xremote_app_view_alloc2(app, index, xremote_custom_view_alloc, app->context);
    else if(index == XRemoteViewIRCustomEditPage)
        xremote_edit_view_alloc(app, index, app->context);

    if(app->view_ctx != NULL) {
        if(index != XRemoteViewIRCustomEditPage) {
            xremote_app_view_set_previous_callback(app, xremote_control_view_exit_callback);
            xremote_app_set_view_context(app, app->context, NULL);
        }

        /* Remember the page so the remote reopens right where it was left */
        XRemoteAppContext* app_ctx = app->app_ctx;
        if(xremote_control_is_page(index) && app_ctx->last_page != index) {
            app_ctx->last_page = index;
            xremote_app_last_store(app_ctx);
        }

        xremote_app_switch_to_view(app, index);
    }
}

void xremote_control_open_page(XRemoteApp* app, uint32_t page) {
    xremote_app_assert_void(app);
    submenu_set_selected_item(app->submenu, page);

    if(xremote_control_is_page(page))
        xremote_control_submenu_callback(app, page);
    else
        xremote_app_switch_to_submenu(app);
}

XRemoteApp* xremote_control_alloc_ex(XRemoteAppContext* app_ctx, const char* path, uint32_t back) {
    /* Load buttons from given path (or open file browser when path is NULL) */
    XRemoteAppButtons* buttons = xremote_app_buttons_load_path(app_ctx, path);
    xremote_app_assert(buttons, NULL);

    ViewNavigationCallback exit_cb = back == XRemoteViewFavorites ?
                                         xremote_control_submenu_exit_fav_callback :
                                         xremote_control_submenu_exit_callback;

    /* Allocate remote controller app with submenu */
    XRemoteApp* app = xremote_app_alloc(app_ctx);
    xremote_app_set_user_context(app, buttons, xremote_buttons_clear_callback);
    xremote_app_submenu_alloc(app, XRemoteViewIRSubmenu, exit_cb);

    xremote_app_submenu_add(
        app, "General", XRemoteViewIRGeneral, xremote_control_submenu_callback);
    xremote_app_submenu_add(
        app, "Control", XRemoteViewIRControl, xremote_control_submenu_callback);
    xremote_app_submenu_add(
        app, "Navigation", XRemoteViewIRNavigation, xremote_control_submenu_callback);
    xremote_app_submenu_add(
        app, "Playback", XRemoteViewIRPlayback, xremote_control_submenu_callback);
    xremote_app_submenu_add(
        app, "Custom", XRemoteViewIRCustomPage, xremote_control_submenu_callback);
    xremote_app_submenu_add(
        app, "Edit", XRemoteViewIRCustomEditPage, xremote_control_submenu_callback);
    xremote_app_submenu_add(
        app,
        xremote_control_fav_label(app_ctx),
        XREMOTE_CONTROL_FAV_TOGGLE,
        xremote_control_submenu_callback);

    return app;
}

XRemoteApp* xremote_control_alloc(XRemoteAppContext* app_ctx) {
    return xremote_control_alloc_ex(app_ctx, NULL, XRemoteViewSubmenu);
}

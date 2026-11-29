/*!
 *  @file flipper-xremote/xremote.c
    @license This project is released under the GNU GPLv3 License
 *  @copyright (c) 2023 Sandro Kalatozishvili (s.kalatoz@gmail.com)
 *  Modified 2026-11-28 by DaGromflomite (XRemote Plus: Last Remote, Favorites,
 *  Auto-Open Last). See README.md for the list of changes.
 *
 * @brief Entrypoint and factory of the XRemote main app.
 */

#include "xremote.h"
#include "xremote_learn.h"
#include "xremote_control.h"
#include "xremote_settings.h"
#include "xremote_analyzer.h"
#include "xremote_favorites.h"

#include "views/xremote_about_view.h"

#include <toolbox/saved_struct.h>

#define TAG "XRemote"

void xremote_get_version(char* version, size_t length) {
    snprintf(
        version,
        length,
        "%d.%d.%d",
        XREMOTE_VERSION_MAJ,
        XREMOTE_VERSION_MIN,
        XREMOTE_BUILD_NUMBER);
}

static uint32_t xremote_view_exit_callback(void* context) {
    UNUSED(context);
    return XRemoteViewSubmenu;
}

static uint32_t xremote_exit_callback(void* context) {
    UNUSED(context);
    return VIEW_NONE;
}

static void xremote_child_clear_callback(void* context) {
    xremote_app_assert_void(context);
    xremote_app_free((XRemoteApp*)context);
}

/* Open the last used remote straight on its last used page.
 * Falls back to the file browser when there is no last remote yet. */
static XRemoteApp* xremote_open_last_remote(XRemoteApp* app) {
    XRemoteAppContext* ctx = app->app_ctx;
    const char* path = NULL;

    if(xremote_app_last_available(ctx)) path = furi_string_get_cstr(ctx->last_path);

    /* buttons loader overwrites last_path: work on a copy */
    FuriString* copy = path ? furi_string_alloc_set_str(path) : NULL;
    XRemoteApp* child =
        xremote_control_alloc_ex(ctx, copy ? furi_string_get_cstr(copy) : NULL, XRemoteViewSubmenu);
    if(copy) furi_string_free(copy);

    if(child != NULL) {
        xremote_app_set_user_context(app, child, xremote_child_clear_callback);
        xremote_control_open_page(child, ctx->last_page);
    }

    return child;
}

static XRemoteApp* xremote_about_alloc(XRemoteAppContext* app_ctx) {
    XRemoteApp* app = xremote_app_alloc(app_ctx);
    xremote_app_view_alloc(app, XRemoteViewAbout, xremote_about_view_alloc);
    xremote_app_view_set_previous_callback(app, xremote_view_exit_callback);
    return app;
}

void xremote_submenu_callback(void* context, uint32_t index) {
    furi_assert(context);
    XRemoteApp* app = (XRemoteApp*)context;

    /* Cleanup previous app first */
    xremote_app_user_context_free(app);
    XRemoteApp* child = NULL;

    if(index == XRemoteViewLastRemote) {
        xremote_open_last_remote(app);
        return;
    }

    /* Allocate child app and view based on submenu selection */
    if(index == XRemoteViewLearn)
        child = xremote_learn_alloc(app->app_ctx);
    else if(index == XRemoteViewIRSubmenu)
        child = xremote_control_alloc(app->app_ctx);
    else if(index == XRemoteViewAnalyzer)
        child = xremote_analyzer_alloc(app->app_ctx);
    else if(index == XRemoteViewSettings)
        child = xremote_settings_alloc(app->app_ctx);
    else if(index == XRemoteViewAbout)
        child = xremote_about_alloc(app->app_ctx);
    else if(index == XRemoteViewFavorites)
        child = xremote_favorites_alloc(app->app_ctx);

    if(child != NULL) {
        /* Switch to the view of newely allocated app */
        xremote_app_set_user_context(app, child, xremote_child_clear_callback);
        xremote_app_switch_to_view(child, index);
    }
}

static bool xremote_infra_settings_load(bool is_otg_enabled) {
    InfraredSettings settings = {0};
    bool infrared_app_settings_loaded = saved_struct_load(
        INFRARED_SETTINGS_PATH,
        &settings,
        sizeof(InfraredSettings),
        INFRARED_SETTINGS_MAGIC,
        INFRARED_SETTINGS_VERSION);

    if(infrared_app_settings_loaded) {
        if(settings.tx_pin < FuriHalInfraredTxPinMax) {
            furi_hal_infrared_set_tx_output(settings.tx_pin);
            if(settings.otg_enabled != is_otg_enabled) {
                if(settings.otg_enabled) {
                    furi_hal_power_enable_otg();
                } else {
                    furi_hal_power_disable_otg();
                }
            }
        } else {
            FuriHalInfraredTxPin tx_pin_detected = furi_hal_infrared_detect_tx_output();
            furi_hal_infrared_set_tx_output(tx_pin_detected);
            if(tx_pin_detected != FuriHalInfraredTxPinInternal) {
                furi_hal_power_enable_otg();
            }
        }
    }

    return infrared_app_settings_loaded;
}

static void xremote_infra_settings_restore(bool was_otg_enabled) {
    furi_hal_infrared_set_tx_output(FuriHalInfraredTxPinInternal);
    if(furi_hal_power_is_otg_enabled() != was_otg_enabled) {
        if(was_otg_enabled) {
            furi_hal_power_enable_otg();
        } else {
            furi_hal_power_disable_otg();
        }
    }
}

int32_t xremote_main(void* p) {
    /* Allocate context and main application */
    XRemoteAppContext* context = xremote_app_context_alloc(p);
    XRemoteApp* app = xremote_app_alloc(context);

    /* Allocate and build the menu */
    xremote_app_submenu_alloc(app, XRemoteViewSubmenu, xremote_exit_callback);
    xremote_app_submenu_add(app, "Last Remote", XRemoteViewLastRemote, xremote_submenu_callback);
    xremote_app_submenu_add(app, "Favorites", XRemoteViewFavorites, xremote_submenu_callback);
    xremote_app_submenu_add(app, "Learn", XRemoteViewLearn, xremote_submenu_callback);
    xremote_app_submenu_add(app, "Saved", XRemoteViewIRSubmenu, xremote_submenu_callback);
    xremote_app_submenu_add(app, "Analyzer", XRemoteViewAnalyzer, xremote_submenu_callback);
    xremote_app_submenu_add(app, "Settings", XRemoteViewSettings, xremote_submenu_callback);
    xremote_app_submenu_add(app, "About", XRemoteViewAbout, xremote_submenu_callback);

    /* Load infrared settings and save OTG state */
    bool is_otg_enabled = furi_hal_power_is_otg_enabled();
    bool infra_settings_loaded = xremote_infra_settings_load(is_otg_enabled);

    /* Open last used remote right away (if enabled), otherwise the main menu */
    bool opened = false;
    if(context->app_settings->open_last && xremote_app_last_available(context))
        opened = xremote_open_last_remote(app) != NULL;

    if(!opened) xremote_app_switch_to_view(app, XRemoteViewSubmenu);
    view_dispatcher_run(app->app_ctx->view_dispatcher);

    /* Restore infrared settings and OTG state */
    if(infra_settings_loaded) xremote_infra_settings_restore(is_otg_enabled);

    /* Cleanup and exit */
    xremote_app_free(app);
    xremote_app_context_free(context);
    return 0;
}

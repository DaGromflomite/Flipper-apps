/*!
 *  @file flipper-xremote/xremote_favorites.h
    @license This project is released under the GNU GPLv3 License
 *  @copyright (c) 2026 DaGromflomite (XRemote Plus addition)
 *
 * @brief Favorites menu: one-click access to saved remotes (XRemote Plus).
 */

#pragma once

#include "xremote_app.h"

XRemoteApp* xremote_favorites_alloc(XRemoteAppContext* app_ctx);
void xremote_favorites_menu_refresh(void* fav_app);

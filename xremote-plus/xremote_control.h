/*!
 *  @file flipper-xremote/xremote_control.h
    @license This project is released under the GNU GPLv3 License
 *  @copyright (c) 2023 Sandro Kalatozishvili (s.kalatoz@gmail.com)
 *
 * @brief Remote controller application menu and view factory.
 */

#pragma once

#include "xremote_app.h"

XRemoteApp* xremote_control_alloc(XRemoteAppContext* app_ctx);

/* Open the remote at `path` (or show the file browser when NULL).
 * `back` is the view to return to: XRemoteViewSubmenu or XRemoteViewFavorites. */
XRemoteApp* xremote_control_alloc_ex(XRemoteAppContext* app_ctx, const char* path, uint32_t back);

/* Jump straight into a remote page (General, Control, ...) or the page list */
void xremote_control_open_page(XRemoteApp* app, uint32_t page);

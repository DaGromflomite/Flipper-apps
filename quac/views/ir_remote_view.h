// QuAC IR Remote view — renders all commands of an .ir file as an on-screen
// remote you navigate and fire. Self-contained (no XRemote dependency); button
// layout/behavior inspired by kala13x's flipper-xremote (GPLv3).
#pragma once

#include <gui/view.h>
#include <furi.h>

typedef struct IRRemoteView IRRemoteView;

// Fired when the user presses OK on a button; index into the command list.
typedef void (*IRRemoteTxCallback)(void* context, uint32_t index);

IRRemoteView* ir_remote_view_alloc(void);
void ir_remote_view_free(IRRemoteView* v);
View* ir_remote_view_get_view(IRRemoteView* v);

// title is copied internally. names is BORROWED (must outlive display); each
// entry is a FuriString* command label shown at that display position. order is
// BORROWED: order[i] is the command index IN THE FILE to transmit for display
// position i (lets display order differ from file order). count is the number
// of commands. Both names and order may be mutated in-place by reorder mode.
void ir_remote_view_set_data(
    IRRemoteView* v,
    const char* title,
    FuriString** names,
    uint32_t* order,
    size_t count);

// Fired (with no args) when the user finishes reordering, so the host can persist.
typedef void (*IRRemoteSaveCallback)(void* context);

void ir_remote_view_set_tx_callback(IRRemoteView* v, IRRemoteTxCallback cb, void* context);
void ir_remote_view_set_save_callback(IRRemoteView* v, IRRemoteSaveCallback cb, void* context);

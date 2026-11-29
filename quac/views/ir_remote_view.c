#include "ir_remote_view.h"

#include <gui/canvas.h>
#include <gui/elements.h>
#include <input/input.h>
#include <furi.h>

// Layout + button/icon drawing are ported from kala13x's flipper-xremote (GPLv3,
// (c) 2023 Sandro Kalatozishvili): fixed 5-button pages mapped to the d-pad, so
// a loaded .ir remote looks and behaves exactly like XRemote.

#define IRR_TITLE_MAX 48
#define IRR_PER_PAGE  4

typedef enum {
    IRRIconEnter,
    IRRIconArrowUp,
    IRRIconArrowDown,
    IRRIconArrowLeft,
    IRRIconArrowRight,
    IRRIconBack,
    IRRIconPause,
    IRRIconOk,
} IRRIcon;

struct IRRemoteView {
    View* view;
    IRRemoteTxCallback tx_callback;
    void* tx_context;
    IRRemoteSaveCallback save_callback; // kept for API compat; unused in this view
    void* save_context;
};

typedef struct {
    char title[IRR_TITLE_MAX];
    FuriString** names; // display order, borrowed
    uint32_t* order; // display position -> file command index, borrowed
    size_t count;
    size_t page; // current page (0-based)
    int pressed_slot; // 0..4 slot being pressed (for animation), -1 = none
} IRRemoteModel;

// Four fire buttons per page, mapped to the d-pad (Up/Down/Left/Right).
// OK and Back are reserved for paging (OK = next page, Back = prev page / hold = exit).
static const IRRIcon IRR_SLOT_ICON[IRR_PER_PAGE] = {
    IRRIconArrowUp, // Up
    IRRIconArrowDown, // Down
    IRRIconArrowLeft, // Left
    IRRIconArrowRight, // Right
};
static const uint8_t IRR_SLOT_Y[IRR_PER_PAGE] = {28, 48, 68, 88};

// --- ported icon drawing (xremote_canvas_draw_icon subset) ---
static void irr_draw_icon(Canvas* canvas, uint8_t x, uint8_t y, IRRIcon icon) {
    if(icon == IRRIconEnter) {
        canvas_draw_circle(canvas, x - 2, y, 4);
        canvas_draw_disc(canvas, x - 2, y, 2);
    } else if(icon == IRRIconBack) {
        canvas_draw_triangle(canvas, x - 4, y - 2, 5, 3, CanvasDirectionRightToLeft);
        canvas_draw_line(canvas, x + 2, y + 1, x + 1, y + 2);
        canvas_draw_line(canvas, x + 2, y, x + 1, y - 1);
        canvas_draw_line(canvas, x, y - 2, x - 5, y - 2);
        canvas_draw_line(canvas, x, y + 3, x - 3, y + 3);
    } else if(icon == IRRIconArrowUp) {
        canvas_draw_triangle(canvas, x - 2, y - 2, 5, 3, CanvasDirectionBottomToTop);
        canvas_draw_line(canvas, x - 2, y - 3, x - 2, y + 4);
    } else if(icon == IRRIconArrowDown) {
        canvas_draw_triangle(canvas, x - 2, y + 2, 5, 3, CanvasDirectionTopToBottom);
        canvas_draw_line(canvas, x - 2, y - 4, x - 2, y + 3);
    } else if(icon == IRRIconArrowLeft) {
        canvas_draw_triangle(canvas, x - 4, y, 5, 3, CanvasDirectionRightToLeft);
        canvas_draw_line(canvas, x + 2, y, x - 5, y);
    } else if(icon == IRRIconArrowRight) {
        canvas_draw_triangle(canvas, x, y, 5, 3, CanvasDirectionLeftToRight);
        canvas_draw_line(canvas, x - 6, y, x + 1, y);
    } else if(icon == IRRIconPause) {
        canvas_draw_line(canvas, x - 3, y - 2, x - 3, y + 2);
        canvas_draw_line(canvas, x - 1, y - 2, x - 1, y + 2);
    } else if(icon == IRRIconOk) {
        canvas_draw_str(canvas, x - 7, y + 4, "OK");
    }
}

// --- ported wide pill button (xremote_canvas_draw_button_wide) ---
static void irr_draw_button_wide(
    Canvas* canvas,
    bool pressed,
    uint8_t x,
    uint8_t y,
    const char* text,
    IRRIcon icon) {
    elements_slightly_rounded_frame(canvas, x + 4, y, 56, 15);
    if(pressed) {
        elements_slightly_rounded_box(canvas, x + 6, y + 2, 52, 11);
        canvas_set_color(canvas, ColorWhite);
    }
    irr_draw_icon(canvas, x + 15, y + 7, icon);
    elements_multiline_text_aligned(canvas, x + 22, y + 10, AlignLeft, AlignBottom, text);
    canvas_set_color(canvas, ColorBlack);
}

static size_t irr_total_pages(const IRRemoteModel* m) {
    if(m->count == 0) return 1;
    return (m->count + IRR_PER_PAGE - 1) / IRR_PER_PAGE;
}

// Portrait layout (64 x 128): XRemote-style page of 5 d-pad buttons.
static void ir_remote_view_draw_callback(Canvas* canvas, void* context) {
    furi_assert(canvas);
    IRRemoteModel* m = (IRRemoteModel*)context;

    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);

    // Header: remote name + page
    canvas_set_font(canvas, FontPrimary);
    elements_multiline_text_aligned(
        canvas, 32, 1, AlignCenter, AlignTop, m->title[0] ? m->title : "IR Remote");
    canvas_set_font(canvas, FontSecondary);
    if(m->count) {
        char sub[24];
        size_t tp = irr_total_pages(m);
        if(tp > 1) {
            snprintf(sub, sizeof(sub), "Page %u/%u", (unsigned)(m->page + 1), (unsigned)tp);
        } else {
            snprintf(sub, sizeof(sub), "press a button");
        }
        elements_multiline_text_aligned(canvas, 32, 13, AlignCenter, AlignTop, sub);
    }
    canvas_draw_line(canvas, 0, 23, 64, 23);

    if(m->count == 0) {
        elements_multiline_text_aligned(canvas, 32, 60, AlignCenter, AlignTop, "No buttons");
        return;
    }

    // Five d-pad buttons for this page
    for(int slot = 0; slot < IRR_PER_PAGE; slot++) {
        size_t idx = m->page * IRR_PER_PAGE + (size_t)slot;
        if(idx >= m->count) break;
        const char* label = furi_string_get_cstr(m->names[idx]);
        irr_draw_button_wide(
            canvas, m->pressed_slot == slot, 0, IRR_SLOT_Y[slot], label, IRR_SLOT_ICON[slot]);
    }

    // Footer: paging controls
    canvas_set_font(canvas, FontSecondary);
    if(irr_total_pages(m) > 1) {
        // Back = prev page (left), OK = next page (right), hold Back = exit
        irr_draw_icon(canvas, 6, 124, IRRIconBack);
        canvas_draw_str(canvas, 12, 127, "prev");
        canvas_draw_str(canvas, 38, 127, "next");
        irr_draw_icon(canvas, 62, 124, IRRIconArrowRight);
    } else {
        irr_draw_icon(canvas, 6, 124, IRRIconBack);
        canvas_draw_str(canvas, 12, 127, "exit");
    }
}

static int irr_key_to_slot(InputKey key) {
    switch(key) {
    case InputKeyUp:
        return 0;
    case InputKeyDown:
        return 1;
    case InputKeyLeft:
        return 2;
    case InputKeyRight:
        return 3;
    default:
        return -1;
    }
}

static bool ir_remote_view_input_callback(InputEvent* event, void* context) {
    IRRemoteView* v = context;

    // OK = next page
    if(event->key == InputKeyOk) {
        if(event->type == InputTypeShort) {
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    size_t tp = irr_total_pages(m);
                    if(tp > 1) m->page = (m->page + 1) % tp;
                    m->pressed_slot = -1;
                },
                true);
        }
        return true; // consume all OK events
    }

    // Back: short = previous page, long = exit
    if(event->key == InputKeyBack) {
        if(event->type == InputTypeLong) {
            return false; // let the view dispatcher navigate back (exit)
        }
        if(event->type == InputTypeShort) {
            bool paged = false;
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    size_t tp = irr_total_pages(m);
                    if(tp > 1) {
                        m->page = (m->page + tp - 1) % tp; // previous page
                        m->pressed_slot = -1;
                        paged = true;
                    }
                },
                true);
            return paged; // single page: don't consume -> Back exits
        }
        return true; // consume press/release
    }

    // Up/Down/Left/Right = the four fire buttons
    int slot = irr_key_to_slot(event->key);
    if(slot < 0) return false;

    if(event->type == InputTypePress) {
        with_view_model(v->view, IRRemoteModel * m, { m->pressed_slot = slot; }, true);
        return true;
    }
    if(event->type == InputTypeRelease) {
        with_view_model(v->view, IRRemoteModel * m, { m->pressed_slot = -1; }, true);
        return true;
    }
    if(event->type == InputTypeShort) {
        uint32_t fidx = 0;
        bool fire = false;
        with_view_model(
            v->view,
            IRRemoteModel * m,
            {
                size_t idx = m->page * IRR_PER_PAGE + (size_t)slot;
                if(idx < m->count) {
                    fidx = m->order ? m->order[idx] : (uint32_t)idx;
                    fire = true;
                }
            },
            false);
        if(fire && v->tx_callback) v->tx_callback(v->tx_context, fidx);
        return true;
    }
    return true;
}

IRRemoteView* ir_remote_view_alloc(void) {
    IRRemoteView* v = malloc(sizeof(IRRemoteView));
    v->tx_callback = NULL;
    v->tx_context = NULL;
    v->save_callback = NULL;
    v->save_context = NULL;
    v->view = view_alloc();
    view_set_orientation(v->view, ViewOrientationVertical);
    view_set_context(v->view, v);
    view_allocate_model(v->view, ViewModelTypeLocking, sizeof(IRRemoteModel));
    view_set_draw_callback(v->view, ir_remote_view_draw_callback);
    view_set_input_callback(v->view, ir_remote_view_input_callback);
    with_view_model(
        v->view,
        IRRemoteModel * m,
        {
            m->title[0] = '\0';
            m->names = NULL;
            m->order = NULL;
            m->count = 0;
            m->page = 0;
            m->pressed_slot = -1;
        },
        true);
    return v;
}

void ir_remote_view_free(IRRemoteView* v) {
    furi_assert(v);
    view_free(v->view);
    free(v);
}

View* ir_remote_view_get_view(IRRemoteView* v) {
    furi_assert(v);
    return v->view;
}

void ir_remote_view_set_data(
    IRRemoteView* v,
    const char* title,
    FuriString** names,
    uint32_t* order,
    size_t count) {
    furi_assert(v);
    with_view_model(
        v->view,
        IRRemoteModel * m,
        {
            if(title) {
                strncpy(m->title, title, IRR_TITLE_MAX - 1);
                m->title[IRR_TITLE_MAX - 1] = '\0';
            } else {
                m->title[0] = '\0';
            }
            m->names = names;
            m->order = order;
            m->count = count;
            m->page = 0;
            m->pressed_slot = -1;
        },
        true);
}

void ir_remote_view_set_tx_callback(IRRemoteView* v, IRRemoteTxCallback cb, void* context) {
    furi_assert(v);
    v->tx_callback = cb;
    v->tx_context = context;
}

void ir_remote_view_set_save_callback(IRRemoteView* v, IRRemoteSaveCallback cb, void* context) {
    furi_assert(v);
    v->save_callback = cb;
    v->save_context = context;
}

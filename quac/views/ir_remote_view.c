#include "ir_remote_view.h"

#include <gui/canvas.h>
#include <gui/elements.h>
#include <input/input.h>
#include <furi.h>

// Button/icon drawing is ported from kala13x's flipper-xremote (GPLv3,
// (c) 2023 Sandro Kalatozishvili) so the on-screen remote matches XRemote's look.

#define IRR_TITLE_MAX 48
#define IRR_VISIBLE   5 // pills visible at once in portrait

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
    IRRemoteSaveCallback save_callback;
    void* save_context;
};

typedef struct {
    char title[IRR_TITLE_MAX];
    FuriString** names; // borrowed, display order, mutable
    uint32_t* order; // borrowed, display->file index, mutable
    size_t count;
    size_t selected;
    size_t top;
    bool move_mode;
} IRRemoteModel;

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

// Case-insensitive substring search (strcasestr is not available in the FW toolchain).
static bool irr_has(const char* haystack, const char* needle_lc) {
    char buf[IRR_TITLE_MAX];
    size_t j = 0;
    for(size_t i = 0; haystack[i] && j < sizeof(buf) - 1; i++) {
        char c = haystack[i];
        if(c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        buf[j++] = c;
    }
    buf[j] = '\0';
    return strstr(buf, needle_lc) != NULL;
}

// Pick an icon that matches a command's name (best-effort, XRemote-style).
static IRRIcon irr_icon_for_name(const char* n) {
    if(!n) return IRRIconOk;
    if(irr_has(n, "power")) return IRRIconEnter;
    if(irr_has(n, "mute")) return IRRIconPause;
    if(irr_has(n, "vol") && irr_has(n, "up")) return IRRIconArrowUp;
    if(irr_has(n, "vol") && (irr_has(n, "dn") || irr_has(n, "down"))) return IRRIconArrowDown;
    if(irr_has(n, "ch") && (irr_has(n, "next") || irr_has(n, "up"))) return IRRIconArrowUp;
    if(irr_has(n, "ch") && (irr_has(n, "prev") || irr_has(n, "dn") || irr_has(n, "down")))
        return IRRIconArrowDown;
    if(irr_has(n, "up")) return IRRIconArrowUp;
    if(irr_has(n, "down") || irr_has(n, "dn")) return IRRIconArrowDown;
    if(irr_has(n, "left")) return IRRIconArrowLeft;
    if(irr_has(n, "right")) return IRRIconArrowRight;
    if(irr_has(n, "back") || irr_has(n, "exit")) return IRRIconBack;
    if(irr_has(n, "ok") || irr_has(n, "enter") || irr_has(n, "select")) return IRRIconEnter;
    return IRRIconOk;
}

static void ir_remote_fix_window(IRRemoteModel* m) {
    if(m->count == 0) {
        m->selected = 0;
        m->top = 0;
        return;
    }
    if(m->selected < m->top) m->top = m->selected;
    if(m->selected >= m->top + IRR_VISIBLE) m->top = m->selected - (IRR_VISIBLE - 1);
}

// Portrait layout (64 x 128), XRemote-style pill stack.
static void ir_remote_view_draw_callback(Canvas* canvas, void* context) {
    furi_assert(canvas);
    IRRemoteModel* m = (IRRemoteModel*)context;

    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);

    // Header: remote name + position / move indicator
    canvas_set_font(canvas, FontPrimary);
    elements_multiline_text_aligned(
        canvas, 32, 2, AlignCenter, AlignTop, m->title[0] ? m->title : "IR Remote");
    canvas_set_font(canvas, FontSecondary);
    if(m->count) {
        char sub[16];
        if(m->move_mode) {
            snprintf(sub, sizeof(sub), "- MOVE -");
        } else {
            snprintf(sub, sizeof(sub), "%u/%u", (unsigned)(m->selected + 1), (unsigned)m->count);
        }
        elements_multiline_text_aligned(canvas, 32, 14, AlignCenter, AlignTop, sub);
    }
    canvas_draw_line(canvas, 0, 23, 64, 23);

    if(m->count == 0) {
        elements_multiline_text_aligned(canvas, 32, 60, AlignCenter, AlignTop, "No buttons");
        return;
    }

    // Pills
    for(size_t i = 0; i < IRR_VISIBLE && (m->top + i) < m->count; i++) {
        size_t idx = m->top + i;
        uint8_t y = 27 + (uint8_t)i * 18;
        const char* label = furi_string_get_cstr(m->names[idx]);
        bool hot = (idx == m->selected);
        irr_draw_button_wide(canvas, hot, 0, y, label, irr_icon_for_name(label));
        // In move mode, mark the grabbed button with up/down carets
        if(hot && m->move_mode) {
            canvas_draw_str(canvas, 0, y + 11, ">");
        }
    }

    // Footer
    canvas_set_font(canvas, FontSecondary);
    if(m->move_mode) {
        elements_multiline_text_aligned(canvas, 2, 128, AlignLeft, AlignBottom, "OK: done");
    } else {
        irr_draw_icon(canvas, 6, 124, IRRIconBack);
        elements_multiline_text_aligned(canvas, 12, 128, AlignLeft, AlignBottom, "Exit");
    }
}

static void irr_swap(IRRemoteModel* m, size_t a, size_t b) {
    FuriString* tn = m->names[a];
    m->names[a] = m->names[b];
    m->names[b] = tn;
    if(m->order) {
        uint32_t to = m->order[a];
        m->order[a] = m->order[b];
        m->order[b] = to;
    }
}

static bool ir_remote_view_input_callback(InputEvent* event, void* context) {
    IRRemoteView* v = context;

    // Long-press OK enters reorder (move) mode
    if(event->type == InputTypeLong && event->key == InputKeyOk) {
        with_view_model(
            v->view,
            IRRemoteModel * m,
            {
                if(m->count > 1 && !m->move_mode) m->move_mode = true;
            },
            true);
        return true;
    }

    // Back: leave move mode (and save) or navigate out
    if(event->key == InputKeyBack && event->type == InputTypeShort) {
        bool was_move = false;
        with_view_model(
            v->view,
            IRRemoteModel * m,
            {
                if(m->move_mode) {
                    m->move_mode = false;
                    was_move = true;
                }
            },
            true);
        if(was_move) {
            if(v->save_callback) v->save_callback(v->save_context);
            return true;
        }
        return false; // navigate back
    }

    if(event->type == InputTypeShort || event->type == InputTypeRepeat) {
        // Portrait (ViewOrientationVertical) rotates the d-pad, so accept either
        // axis: Up/Left = previous, Down/Right = next. Works held any way.
        if(event->key == InputKeyUp || event->key == InputKeyLeft) {
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    if(m->count) {
                        if(m->move_mode) {
                            if(m->selected > 0) {
                                irr_swap(m, m->selected, m->selected - 1);
                                m->selected--;
                            }
                        } else {
                            if(m->selected == 0)
                                m->selected = m->count - 1;
                            else
                                m->selected--;
                        }
                        ir_remote_fix_window(m);
                    }
                },
                true);
            return true;
        } else if(event->key == InputKeyDown || event->key == InputKeyRight) {
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    if(m->count) {
                        if(m->move_mode) {
                            if(m->selected + 1 < m->count) {
                                irr_swap(m, m->selected, m->selected + 1);
                                m->selected++;
                            }
                        } else {
                            if(m->selected + 1 >= m->count)
                                m->selected = 0;
                            else
                                m->selected++;
                        }
                        ir_remote_fix_window(m);
                    }
                },
                true);
            return true;
        } else if(event->key == InputKeyOk && event->type == InputTypeShort) {
            bool finished_move = false;
            uint32_t fidx = 0;
            bool have = false;
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    if(m->move_mode) {
                        m->move_mode = false;
                        finished_move = true;
                    } else if(m->count) {
                        fidx = m->order ? m->order[m->selected] : (uint32_t)m->selected;
                        have = true;
                    }
                },
                true);
            if(finished_move) {
                if(v->save_callback) v->save_callback(v->save_context);
            } else if(have && v->tx_callback) {
                v->tx_callback(v->tx_context, fidx);
            }
            return true;
        }
    }
    return false;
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
            m->selected = 0;
            m->top = 0;
            m->move_mode = false;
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
            m->selected = 0;
            m->top = 0;
            m->move_mode = false;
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

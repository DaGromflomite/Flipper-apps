#include "ir_remote_view.h"

#include <gui/canvas.h>
#include <gui/elements.h>
#include <input/input.h>
#include <furi.h>

// Module layout + button/icon drawing follow kala13x's flipper-xremote (GPLv3,
// (c) 2023 Sandro Kalatozishvili): the remote is a set of 5-button d-pad "modules"
// (General / Control / Navigation / Playback). Back returns to the module picker,
// hold Back exits. A trailing "Other" module holds any remaining commands.

#define IRR_TITLE_MAX      48
#define IRR_OTHER_MAX      60
#define IRR_OTHER_PER_PAGE 4

typedef enum {
    IRRIconEnter,
    IRRIconArrowUp,
    IRRIconArrowDown,
    IRRIconArrowLeft,
    IRRIconArrowRight,
    IRRIconBack,
    IRRIconOk,
} IRRIcon;

typedef struct {
    InputKey key;
    const char* cmd; // XRemote command name for this slot
    IRRIcon icon;
} IRRSlot;

typedef struct {
    const char* name;
    IRRSlot slots[5];
} IRRModule;

#define IRR_NSTD 4
static const IRRModule IRR_MODULES[IRR_NSTD] = {
    {"General",
     {{InputKeyOk, "Power", IRRIconEnter},
      {InputKeyUp, "Input", IRRIconArrowUp},
      {InputKeyDown, "Setup", IRRIconArrowDown},
      {InputKeyLeft, "Menu", IRRIconArrowLeft},
      {InputKeyRight, "List", IRRIconArrowRight}}},
    {"Control",
     {{InputKeyOk, "Play_pa", IRRIconEnter},
      {InputKeyUp, "Ch_next", IRRIconArrowUp},
      {InputKeyDown, "Ch_prev", IRRIconArrowDown},
      {InputKeyLeft, "Vol_dn", IRRIconArrowLeft},
      {InputKeyRight, "Vol_up", IRRIconArrowRight}}},
    {"Navigation",
     {{InputKeyOk, "Ok", IRRIconEnter},
      {InputKeyUp, "Up", IRRIconArrowUp},
      {InputKeyDown, "Down", IRRIconArrowDown},
      {InputKeyLeft, "Left", IRRIconArrowLeft},
      {InputKeyRight, "Right", IRRIconArrowRight}}},
    {"Playback",
     {{InputKeyOk, "Pause", IRRIconEnter},
      {InputKeyUp, "Next", IRRIconArrowUp},
      {InputKeyDown, "Prev", IRRIconArrowDown},
      {InputKeyLeft, "Fast_ba", IRRIconArrowLeft},
      {InputKeyRight, "Fast_fo", IRRIconArrowRight}}},
};
#define IRR_OTHER_MODULE IRR_NSTD // index 4 = the "Other" module

static const uint8_t IRR_SLOT_Y[5] = {27, 45, 63, 81, 99};
static const uint8_t IRR_OTHER_Y[4] = {28, 48, 68, 88};

typedef enum { IRR_STATE_SELECTOR, IRR_STATE_PAGE } IRRState;

struct IRRemoteView {
    View* view;
    IRRemoteTxCallback tx_callback;
    void* tx_context;
    IRRemoteSaveCallback save_callback; // kept for API compat; unused
    void* save_context;
};

typedef struct {
    char title[IRR_TITLE_MAX];
    FuriString** names; // borrowed, display order
    uint32_t* order; // borrowed, display pos -> tx index
    size_t count;

    IRRState state;
    int module; // current module (0..3 standard, 4 = other)
    size_t sel; // selector cursor
    int pressed_slot; // 0..4 pressed (animation), -1 none
    size_t other_page;

    // computed in set_data:
    int menu[6]; // available module indices, in order
    size_t menu_count;
    uint8_t other_idx[IRR_OTHER_MAX]; // display positions of leftover commands
    size_t other_count;
} IRRemoteModel;

// ---------- icon + button drawing (ported from XRemote) ----------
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
    } else if(icon == IRRIconOk) {
        canvas_draw_str(canvas, x - 7, y + 4, "OK");
    }
}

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

// ---------- command name matching (case-insensitive + light aliases) ----------
static bool irr_ieq(const char* a, const char* b) {
    size_t i = 0;
    for(; a[i] && b[i]; i++) {
        char ca = a[i], cb = b[i];
        if(ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if(cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if(ca != cb) return false;
    }
    return a[i] == '\0' && b[i] == '\0';
}

// Does display command `name` satisfy the XRemote slot command `cmd`?
static bool irr_match(const char* name, const char* cmd) {
    if(irr_ieq(name, cmd)) return true;
    if(irr_ieq(cmd, "Setup") && (irr_ieq(name, "Settings") || irr_ieq(name, "Config"))) return true;
    if(irr_ieq(cmd, "Ok") && (irr_ieq(name, "Enter") || irr_ieq(name, "Select"))) return true;
    if(irr_ieq(cmd, "Menu") && irr_ieq(name, "Home")) return true;
    if(irr_ieq(cmd, "Play_pa") && (irr_ieq(name, "Play_pause") || irr_ieq(name, "Play")))
        return true;
    if(irr_ieq(cmd, "List") && irr_ieq(name, "Guide")) return true;
    return false;
}

// Find the display index of the command for a slot, or -1.
static int irr_find(IRRemoteModel* m, const char* cmd) {
    for(size_t i = 0; i < m->count; i++) {
        if(irr_match(furi_string_get_cstr(m->names[i]), cmd)) return (int)i;
    }
    return -1;
}

// Is display command i used by any standard module slot?
static bool irr_is_mapped(IRRemoteModel* m, size_t i) {
    const char* name = furi_string_get_cstr(m->names[i]);
    for(int md = 0; md < IRR_NSTD; md++) {
        for(int s = 0; s < 5; s++) {
            if(irr_match(name, IRR_MODULES[md].slots[s].cmd)) return true;
        }
    }
    return false;
}

static void irr_compute_menu(IRRemoteModel* m) {
    m->menu_count = 0;
    m->other_count = 0;
    // standard modules that have at least one matching command
    for(int md = 0; md < IRR_NSTD; md++) {
        bool any = false;
        for(int s = 0; s < 5; s++) {
            if(irr_find(m, IRR_MODULES[md].slots[s].cmd) >= 0) {
                any = true;
                break;
            }
        }
        if(any) m->menu[m->menu_count++] = md;
    }
    // leftover commands -> Other
    for(size_t i = 0; i < m->count && m->other_count < IRR_OTHER_MAX; i++) {
        if(!irr_is_mapped(m, i)) m->other_idx[m->other_count++] = (uint8_t)i;
    }
    if(m->other_count > 0) m->menu[m->menu_count++] = IRR_OTHER_MODULE;
}

static size_t irr_other_pages(IRRemoteModel* m) {
    if(m->other_count == 0) return 1;
    return (m->other_count + IRR_OTHER_PER_PAGE - 1) / IRR_OTHER_PER_PAGE;
}

// ---------- drawing ----------
static void irr_draw_selector(Canvas* canvas, IRRemoteModel* m) {
    canvas_set_font(canvas, FontPrimary);
    elements_multiline_text_aligned(
        canvas, 32, 1, AlignCenter, AlignTop, m->title[0] ? m->title : "Remote");
    canvas_draw_line(canvas, 0, 13, 64, 13);
    canvas_set_font(canvas, FontSecondary);
    // list the available modules
    for(size_t i = 0; i < m->menu_count; i++) {
        int y = 16 + (int)i * 13;
        const char* label = (m->menu[i] == IRR_OTHER_MODULE) ? "Other" :
                                                               IRR_MODULES[m->menu[i]].name;
        if(i == m->sel) {
            canvas_draw_box(canvas, 0, y - 1, 64, 12);
            canvas_set_color(canvas, ColorWhite);
        }
        canvas_draw_str(canvas, 4, y + 8, label);
        canvas_set_color(canvas, ColorBlack);
    }
}

static void irr_draw_page(Canvas* canvas, IRRemoteModel* m) {
    canvas_set_font(canvas, FontPrimary);
    const char* mod_name =
        (m->module == IRR_OTHER_MODULE) ? "Other" : IRR_MODULES[m->module].name;
    elements_multiline_text_aligned(canvas, 32, 1, AlignCenter, AlignTop, mod_name);
    canvas_set_font(canvas, FontSecondary);

    if(m->module == IRR_OTHER_MODULE) {
        size_t tp = irr_other_pages(m);
        if(tp > 1) {
            char sub[16];
            snprintf(sub, sizeof(sub), "%u/%u", (unsigned)(m->other_page + 1), (unsigned)tp);
            elements_multiline_text_aligned(canvas, 32, 13, AlignCenter, AlignTop, sub);
        }
        canvas_draw_line(canvas, 0, 23, 64, 23);
        static const IRRIcon oi[4] = {
            IRRIconArrowUp, IRRIconArrowDown, IRRIconArrowLeft, IRRIconArrowRight};
        for(int s = 0; s < IRR_OTHER_PER_PAGE; s++) {
            size_t k = m->other_page * IRR_OTHER_PER_PAGE + (size_t)s;
            if(k >= m->other_count) break;
            const char* label = furi_string_get_cstr(m->names[m->other_idx[k]]);
            irr_draw_button_wide(canvas, m->pressed_slot == s, 0, IRR_OTHER_Y[s], label, oi[s]);
        }
        irr_draw_icon(canvas, 6, 124, IRRIconBack);
        canvas_draw_str(canvas, 12, 127, "menu");
        if(irr_other_pages(m) > 1) canvas_draw_str(canvas, 40, 127, "OK>pg");
        return;
    }

    canvas_draw_line(canvas, 0, 15, 64, 15);
    const IRRModule* mod = &IRR_MODULES[m->module];
    for(int s = 0; s < 5; s++) {
        int idx = irr_find(m, mod->slots[s].cmd);
        if(idx < 0) continue; // command not in this remote: skip the button
        const char* label = furi_string_get_cstr(m->names[idx]);
        irr_draw_button_wide(
            canvas, m->pressed_slot == s, 0, IRR_SLOT_Y[s], label, mod->slots[s].icon);
    }
    irr_draw_icon(canvas, 6, 124, IRRIconBack);
    canvas_draw_str(canvas, 12, 127, "menu  hold:exit");
}

static void ir_remote_view_draw_callback(Canvas* canvas, void* context) {
    furi_assert(canvas);
    IRRemoteModel* m = (IRRemoteModel*)context;
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    if(m->count == 0) {
        canvas_set_font(canvas, FontSecondary);
        elements_multiline_text_aligned(canvas, 32, 60, AlignCenter, AlignTop, "No buttons");
        return;
    }
    if(m->state == IRR_STATE_SELECTOR)
        irr_draw_selector(canvas, m);
    else
        irr_draw_page(canvas, m);
}

// ---------- input ----------
static int irr_slot_for_key(const IRRModule* mod, InputKey key) {
    for(int s = 0; s < 5; s++)
        if(mod->slots[s].key == key) return s;
    return -1;
}

static void irr_fire(IRRemoteView* v, uint32_t tx_index) {
    if(v->tx_callback) v->tx_callback(v->tx_context, tx_index);
}

static bool ir_remote_view_input_callback(InputEvent* event, void* context) {
    IRRemoteView* v = context;

    // Hold Back = exit the remote, from anywhere
    if(event->key == InputKeyBack && event->type == InputTypeLong) {
        return false;
    }

    bool is_selector = false;
    with_view_model(
        v->view, IRRemoteModel * m, { is_selector = (m->state == IRR_STATE_SELECTOR); }, false);

    // ---- SELECTOR ----
    if(is_selector) {
        if(event->type == InputTypeShort || event->type == InputTypeRepeat) {
            if(event->key == InputKeyUp || event->key == InputKeyLeft) {
                with_view_model(
                    v->view,
                    IRRemoteModel * m,
                    {
                        if(m->menu_count) m->sel = (m->sel + m->menu_count - 1) % m->menu_count;
                    },
                    true);
                return true;
            }
            if(event->key == InputKeyDown || event->key == InputKeyRight) {
                with_view_model(
                    v->view,
                    IRRemoteModel * m,
                    {
                        if(m->menu_count) m->sel = (m->sel + 1) % m->menu_count;
                    },
                    true);
                return true;
            }
            if(event->key == InputKeyOk) {
                with_view_model(
                    v->view,
                    IRRemoteModel * m,
                    {
                        if(m->menu_count) {
                            m->module = m->menu[m->sel];
                            m->state = IRR_STATE_PAGE;
                            m->other_page = 0;
                            m->pressed_slot = -1;
                        }
                    },
                    true);
                return true;
            }
        }
        if(event->key == InputKeyBack && event->type == InputTypeShort) {
            return false; // exit from the selector
        }
        return true;
    }

    // ---- PAGE ----
    // Back (short) returns to the module selector
    if(event->key == InputKeyBack && event->type == InputTypeShort) {
        with_view_model(
            v->view,
            IRRemoteModel * m,
            {
                m->state = IRR_STATE_SELECTOR;
                m->pressed_slot = -1;
            },
            true);
        return true;
    }

    // Other module: paginate with OK, fire the 4 d-pad buttons
    bool other = false;
    with_view_model(
        v->view, IRRemoteModel * m, { other = (m->module == IRR_OTHER_MODULE); }, false);

    if(other) {
        if(event->key == InputKeyOk && event->type == InputTypeShort) {
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    size_t tp = irr_other_pages(m);
                    if(tp > 1) m->other_page = (m->other_page + 1) % tp;
                    m->pressed_slot = -1;
                },
                true);
            return true;
        }
        int oslot = -1;
        if(event->key == InputKeyUp)
            oslot = 0;
        else if(event->key == InputKeyDown)
            oslot = 1;
        else if(event->key == InputKeyLeft)
            oslot = 2;
        else if(event->key == InputKeyRight)
            oslot = 3;
        if(oslot < 0) return true;
        if(event->type == InputTypePress) {
            with_view_model(v->view, IRRemoteModel * m, { m->pressed_slot = oslot; }, true);
            return true;
        }
        if(event->type == InputTypeRelease) {
            with_view_model(v->view, IRRemoteModel * m, { m->pressed_slot = -1; }, true);
            return true;
        }
        if(event->type == InputTypeShort) {
            uint32_t tx = 0;
            bool fire = false;
            with_view_model(
                v->view,
                IRRemoteModel * m,
                {
                    size_t k = m->other_page * IRR_OTHER_PER_PAGE + (size_t)oslot;
                    if(k < m->other_count) {
                        size_t di = m->other_idx[k];
                        tx = m->order ? m->order[di] : (uint32_t)di;
                        fire = true;
                    }
                },
                false);
            if(fire) irr_fire(v, tx);
            return true;
        }
        return true;
    }

    // Standard module: physical key -> its slot command
    int slot = -1;
    with_view_model(
        v->view, IRRemoteModel * m, { slot = irr_slot_for_key(&IRR_MODULES[m->module], event->key); },
        false);
    if(slot < 0) return true;

    if(event->type == InputTypePress) {
        with_view_model(v->view, IRRemoteModel * m, { m->pressed_slot = slot; }, true);
        return true;
    }
    if(event->type == InputTypeRelease) {
        with_view_model(v->view, IRRemoteModel * m, { m->pressed_slot = -1; }, true);
        return true;
    }
    if(event->type == InputTypeShort) {
        uint32_t tx = 0;
        bool fire = false;
        with_view_model(
            v->view,
            IRRemoteModel * m,
            {
                int di = irr_find(m, IRR_MODULES[m->module].slots[slot].cmd);
                if(di >= 0) {
                    tx = m->order ? m->order[di] : (uint32_t)di;
                    fire = true;
                }
            },
            false);
        if(fire) irr_fire(v, tx);
        return true;
    }
    return true;
}

// ---------- lifecycle ----------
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
            m->state = IRR_STATE_SELECTOR;
            m->module = 0;
            m->sel = 0;
            m->pressed_slot = -1;
            m->other_page = 0;
            m->menu_count = 0;
            m->other_count = 0;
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
            m->state = IRR_STATE_SELECTOR;
            m->module = 0;
            m->sel = 0;
            m->pressed_slot = -1;
            m->other_page = 0;
            if(count > 0) irr_compute_menu(m);
            else {
                m->menu_count = 0;
                m->other_count = 0;
            }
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

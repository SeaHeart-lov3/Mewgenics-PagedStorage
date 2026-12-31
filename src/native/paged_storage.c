/* Paged Storage: an independent house-inventory presentation layer. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "build_guard.h"
#include "pages.h"

#define GS_VERSION "0.2.18"
#define GS_MAX_ITEMS 1024
#define GS_MAX_BACKGROUNDS 800
#define GS_COORD_LIMIT 2048

typedef int (__cdecl *ApiVersion)(void);
typedef void (__cdecl *ApiLog)(const char *, const char *, ...);
typedef int (__cdecl *ApiInstall)(UINT_PTR, int, void *, void **, int, const char *);
typedef void *(__cdecl *CreateRenderer)(void *, void *, const char *);
typedef void (__cdecl *DrawerUpdate)(void *);
typedef unsigned char (__cdecl *MouseEvent)(void *, void *);
typedef void (__cdecl *ItemClick)(void *);
typedef double *(__cdecl *MousePosition)(void *, double *);
typedef void *(__cdecl *SceneEntity)(void *);
typedef void *(__cdecl *HitLocalPoint)(void *, double *, double *, void *, double);
typedef void *(__cdecl *RefGridBounds)(void *, double *, void *);
typedef void (__cdecl *InstantLayout)(void *);

typedef struct {
    uintptr_t rva;
    const unsigned char *expected;
    void *callback;
    void **original;
    const char *name;
} GSHookPlan;

typedef struct {
    void *pointer;
    uint64_t generation;
    void *vtable;
} GSReference;

typedef struct {
    void *renderer;
    GSReference reference;
    int layer;
    int hidden;
    wchar_t label[24];
} GSControl;

typedef struct { double x, y; } GSCell;

typedef struct {
    GSReference renderer, transform;
    GSCell offset, scale;
    double x, y;
    unsigned char visible;
    int track;
} NativeCell;

typedef struct {
    void *drawer;
    GSReference reference;
    uint64_t item_id;
    int side;
    int ordinal;
    int quest;
    int assigned;
    double rendered_target[3];
    int rendered;
    int rendered_visible;
} GSDrawer;

typedef struct {
    void *owner;
    int equipment;
    void *panels[2];
    GSReference owner_ref;
    GSReference panel_refs[2];
    GSReference scene_ref;
    GSReference manager_ref;
    GSReference entity_ref;
    GSDrawer drawers[GS_MAX_ITEMS];
    int count;
    int items[2];
    int native_columns[2];
    int rows[2];
    GSCell cells[GS_MAX_BACKGROUNDS];
    int side_length, capacity;
    NativeCell background[GS_MAX_BACKGROUNDS];
    double cell_scale;
    double item_scale;
    double item_scale_native;
    double native_scale;
    double native_extent;
    double native_half;
    int background_count, suppressed;
    double height[2];
    double left[2];
    double bottom[2];
    GSCell panel_at_capture;
    double span[2];
    double scale[2];
    int page_count;
    uint64_t page_ids[400];
} GSView;

typedef struct {
    void *owner;
    uint64_t owner_generation;
    GSControl button[6];
    int button_state;
    int hovering;
    DWORD last_ui_tick;
    int captured_click;
    int press_kind;
    int drag_active;
    void *drag_drawer;
    GSReference drag_ref;
    uint64_t drag_id;
    int drag_slot;
    double drag_start[2];
    double drag_point[2];
    int drag_point_valid;
} GSUiState;

typedef struct {
    uint64_t generation;
    void *vtable;
    unsigned char before_owner[0x30];
    void *owner;
    uint64_t fields[6];
    uint64_t sort_fields;
    double target[3];
} GSDrawerState;

static ApiLog log_message;
static CreateRenderer original_renderer;
static void (__cdecl *original_grid)(void *);
static void (__cdecl *original_equipment_grid)(void *);
static DrawerUpdate original_equipment_update, original_equipment_drawer_update;
static DrawerUpdate original_drawer_update;
static MouseEvent original_mouse_event;
static ItemClick original_item_click;
static MousePosition original_mouse_position;
static unsigned char *game_base;
static HINSTANCE own_module;
static volatile LONG initialized;
static int gs_active;
static int gs_mode = 1;
static GSReference gs_candidate;
static int gs_candidate_equipment;
static int gs_opened;
static int gs_capturing;
static int gs_house_rebuilding;
static void __cdecl gs_grid(void *owner);
static void gs_leave_house_view(void);
static int gs_normal_house(void *owner);
static void gs_clear_drag(void);
static int gs_house_activity;
static void *gs_camera;
static uint64_t gs_camera_generation;
static GSView gs;
static GSView gs_pending;
static GSUiState gs_ui;
#define TAB_ROWS 10
/* Toolbar offsets in a 600-unit grid, relative to its top-left. */
static const GSCell house_button_offset = {210.0, 51.0};
static const GSCell equipment_button_offset = {190.0, 59.0};
#define GS_BUTTON_SCALE 1.5
static GSControl tabs[TAB_ROWS+1][3], counter, full_counter, flash, extra_cells[36];
static DWORD flash_until;
static int tab_hover=-1, extra_count;
static int page_point(double *p);
static int tab_at(const double *p);
static void gs_equipment_bounds(void *owner, double bounds[4]);
static void gs_restore_native(void);
static int gs_read(const void *p, void *out, size_t n);
static void gs_capture(void *owner);
static void gs_apply_grid(void);
static void gs_ui_update(void);
static int gs_is_open(void);
static int gs_house_active(void);
static void gs_capture_equip(void *owner);
static void __cdecl gs_equipment_grid(void *owner);
static void __cdecl gs_equipment_update(void *owner);
static void __cdecl gs_equipment_drawer_update(void *drawer);
static void __cdecl gs_equipment_bind(void *drawer, void *item);


static void gs_report(const char *message) {
    if (log_message) log_message("PagedStorage", "%s", message);
}

static int gs_view_live(void);
static int gs_reference_valid(GSReference r);
static int gs_int(const void *p, size_t off);

static void gs_ui_refresh(void) {
    DWORD now = GetTickCount();
    if (gs_house_rebuilding || gs_capturing || now == gs_ui.last_ui_tick) return;
    gs_ui.last_ui_tick = now;
    if (!gs.equipment && gs_reference_valid(gs.owner_ref) && !gs_normal_house(gs.owner)) {
        gs_leave_house_view();
        return;
    }
    if (!gs_view_live() && gs_reference_valid(gs_candidate)) {
        if (gs_candidate_equipment) gs_capture_equip(gs_candidate.pointer);
        else gs_capture(gs_candidate.pointer);
    }
    int open = gs_is_open();
    if (!open) {
        if (gs_opened || gs.suppressed) {
            gs_clear_drag();
            gs_restore_native();
            gs_ui.captured_click = gs_ui.press_kind = 0;
        }
        gs_opened = 0;
    } else if (!gs_opened ||
               gs.native_columns[0] != gs_int(gs.owner, gs.equipment ? 0x5c : 0x50) ||
               gs.rows[0] * gs.native_columns[0] != gs_int(gs.owner, gs.equipment ? 0xbc : 0x74)) {
        if (gs.equipment) gs_capture_equip(gs.owner);
        else gs_capture(gs.owner);
        gs_opened = gs_is_open();
        if (gs_opened) {
            char msg[96];
            snprintf(msg, sizeof(msg), "Storage opened: %d columns x %d rows, cell %.3f x %.3f.",
                     gs.native_columns[0], gs.rows[0], gs.span[0]/gs.native_columns[0], gs.height[0]/gs.rows[0]);
            gs_report(msg);
        }
    }

    gs_ui_update();
}

static int gs_read(const void *p, void *out, size_t n) {
    SIZE_T received = 0;
    return p && ReadProcessMemory(GetCurrentProcess(), p, out, n, &received) && received == n;
}

static void *gs_ptr(const void *p, size_t off) {
    void *value = NULL;
    if (p) gs_read((const unsigned char *)p + off, &value, sizeof(value));
    return value;
}

static int gs_int(const void *p, size_t off) {
    int value = 0;
    if (p) gs_read((const unsigned char *)p + off, &value, sizeof(value));
    return value;
}

static unsigned char gs_byte(const void *p, size_t off) {
    unsigned char value = 0;
    if (p) gs_read((const unsigned char *)p + off, &value, sizeof(value));
    return value;
}

static double gs_double(const void *p, size_t off) {
    double value = 0.0;
    if (p) gs_read((const unsigned char *)p + off, &value, sizeof(value));
    return value;
}

static uint64_t gs_generation(const void *p) {
    uint64_t value = 0;
    if (p) gs_read((const unsigned char *)p - 8, &value, sizeof(value));
    return value;
}

static void gs_write_double(void *p, size_t off, double value) {
    if (p) memcpy((unsigned char *)p + off, &value, sizeof(value));
}

static void gs_write_byte(void *p, size_t off, unsigned char value) {
    if (p) memcpy((unsigned char *)p + off, &value, 1);
}

static GSReference gs_reference(void *pointer) {
    GSReference r = {0};
    struct {
        uint64_t generation;
        void *vtable;
    } identity;
    if (pointer && gs_read((unsigned char *)pointer - 8, &identity, sizeof(identity))) {
        r.pointer = pointer;
        r.generation = identity.generation;
        r.vtable = identity.vtable;
    }
    return r;
}

static int gs_reference_valid(GSReference r) {
    GSReference current = gs_reference(r.pointer);
    return current.pointer && current.generation == r.generation && current.vtable == r.vtable;
}

static int gs_control_valid(const GSControl *c) {
    return gs_reference_valid(c->reference);
}

static int gs_view_live(void) {
    if (gs.equipment)
        return gs_reference_valid(gs.owner_ref) && gs_reference_valid(gs.scene_ref) &&
               gs_reference_valid(gs.entity_ref) && gs_reference_valid(gs.panel_refs[0]);
    return gs_reference_valid(gs.owner_ref) && gs_reference_valid(gs.scene_ref) &&
           gs_reference_valid(gs.entity_ref) && gs_reference_valid(gs.panel_refs[0]) &&
           gs_reference_valid(gs.panel_refs[1]) && gs_reference_valid(gs.manager_ref);
}

static int gs_house_active(void) {
    struct {
        uint64_t generation;
        void *vtable;
        unsigned char before_active[0x50];
        void *active;
    } state;
    return gs.manager_ref.pointer &&
           gs_read((unsigned char *)gs.manager_ref.pointer - 8, &state, sizeof(state)) &&
           state.generation == gs.manager_ref.generation && state.vtable == gs.manager_ref.vtable &&
           state.active && (state.active == gs.panels[0] || state.active == gs.panels[1]);
}

/* In this build the native house iterator compares owner+0x48 with 1
   for quest items. Only mode zero represents the complete ordinary store. */
static int gs_normal_house(void *owner) {
    int mode;
    return owner && gs_read((char*)owner+0x48,&mode,sizeof mode) && mode==0;
}

static int gs_is_open(void) {
    if (!gs_view_live()) return 0;
    void *scene = gs.scene_ref.pointer;
    unsigned char covered = 1;
    if (!scene || !gs_read((unsigned char *)scene + 0x4da, &covered, 1) || covered) return 0;
    if (!gs_read((unsigned char *)scene + 0x4b0, &covered, 1) || covered) return 0;
    if (gs.equipment) {
        void *entity = gs.entity_ref.pointer;
        return gs_int(gs.owner, 0x58) == 1 && entity && gs_ptr(entity, 8) == scene;
    }
    if (!gs_normal_house(gs.owner)) return 0;
    if (gs_ptr(gs.panels[0], 0x20) != scene || !gs_ptr(gs.panels[0], 0x18)) return 0;
    void *active = gs_ptr(gs.manager_ref.pointer, 0x58);
    return active == gs.panels[0] || active == gs.panels[1];
}

static int gs_snapshot(const GSDrawer *d, GSDrawerState *state, int targets) {
    if (!d->drawer || d->drawer != d->reference.pointer ||
        !gs_read((unsigned char *)d->drawer - 8, state,
                 targets ? sizeof(*state) : offsetof(GSDrawerState, sort_fields)) ||
        state->generation != d->reference.generation || state->vtable != d->reference.vtable ||
        state->owner != gs.owner || state->fields[gs.equipment ? 3 : 5] != d->item_id)
        return 0;
    return 1;
}

static int gs_drawer_components(const GSDrawer *d, void **components) {
    GSDrawerState state;
    if (!gs_snapshot(d, &state, 0)) return 0;
    memcpy(components, state.fields + (gs.equipment ? 0 : 2), 3 * sizeof(void *));
    return 1;
}

static GSDrawer *gs_find_in_view(void *drawer) {
    if (!gs_active) return NULL;
    for (int i = 0; i < gs.count; i++)
        if (gs.drawers[i].drawer == drawer) return &gs.drawers[i];
    return NULL;
}

#include "campaign.h"
static void gs_control_show(GSControl *, const char *, double, double, double);
static void gs_control_hide(GSControl *);
static void gs_control_layer(GSControl *, int);
static GSCell gs_panel_position(const GSView *);
static GSCell gs_grid_origin(const GSView *);
#include "native_cells.h"
#include "presentation.h"

static void gs_control_layer(GSControl *c, int layer) {
    if (!c->renderer || gs_int(c->renderer, 0x54) == layer) return;
    int value = layer;
    memcpy((unsigned char *)c->renderer + 0x54, &value, sizeof(value));
    if (gs_byte(c->renderer, 0x11)) {
        void *notify = gs_ptr(gs_ptr(c->renderer, 0), 0x30);
        if (notify) ((void (__cdecl *)(void *))notify)(c->renderer);
    }
}

static void gs_control_show(GSControl *c, const char *name, double x, double y, double scale) {
    c->hidden = 0;
    if (!gs_control_valid(c)) {
        c->label[0] = 0;
        c->renderer = NULL;
        c->reference = (GSReference){0};
        void *scene = gs.scene_ref.pointer;
        void *entity = ((SceneEntity)(void *)(game_base + IQ_RVA_SCENE_ENTITY))(scene);
        if (!entity) return;
        c->renderer = original_renderer(scene, entity, name);
        if (!c->renderer) return;
        c->reference = gs_reference(c->renderer);
        gs_control_layer(c, c->layer);
        char message[128];
        snprintf(message, sizeof(message), "Control %s created.", name);
        gs_report(message);
    }
    void *transform = gs_ptr(c->renderer, 0x40);
    if (!transform) return;
    gs_write_double(transform, 0x80, x);
    gs_write_double(transform, 0x88, y);
    gs_write_double(transform, 0x98, scale);
    gs_write_double(transform, 0xa0, scale);
    gs_write_byte(c->renderer, 0x51, 1);
}

static void gs_control_hide(GSControl *c) {
    if (c->hidden || !gs_control_valid(c)) return;
    gs_write_byte(c->renderer, 0x51, 0);
    c->hidden = 1;
}

static void hide_pages(void) {
    for(int i=0;i<=TAB_ROWS;i++) for(int j=0;j<3;j++) gs_control_hide(&tabs[i][j]);
    hide_extra_cells();
    gs_control_hide(&counter);
    gs_control_hide(&full_counter);
    flash_until=0;
    gs_control_hide(&flash);
    tab_hover=-1;
}

static void gs_hide_all(void) {
    hide_pages();
    gs_control_hide(&gs_ui.button[gs_ui.button_state]);
    gs_ui.hovering = 0;
}

/* 分页仓库 uses the same mixer events as the four native storage sort buttons. */
static void gs_sort_sound(int click) {
    const char *name = click==3 ? "FailToEquipItem_head" : click==2 ? "DrawerMoveTo_Storage" :
                       click ? "InventorySortABCButton_Click" : "InventorySortABCButton_Hover";
    typedef void *(__cdecl *GetAudio)(void *);
    typedef void *(__cdecl *MakeString)(void *, const char *, size_t);
    typedef void (__cdecl *Play)(void *, void *, double, double, double, unsigned char);
    void *audio = ((GetAudio)(void *)(game_base + IQ_RVA_AUDIO_GET))(gs.panels[0]);
    if (!audio) return;
    struct { char buffer[16]; size_t length, capacity; } event = {{0}, 0, 15};
    ((MakeString)(void *)(game_base + IQ_RVA_STRING_CONSTRUCT))(&event, name, strlen(name));
    /* The game consumes the owned event string. */
    ((Play)(void *)(game_base + IQ_RVA_AUDIO_PLAY))(audio, &event, 1.0, 1.0, 0.0, 0);
}

static int gs_button_hit(void);

static int gs_button_state(int selected, int over, int pressed) {
    return (selected ? 3 : 0) + (over ? (pressed ? 2 : 1) : 0);
}

static void gs_page_button(double x, double y, double scale) {
    static const char *const symbols[] = {
        "PSModeUp", "PSModeOver", "PSModeDown",
        "PSModeSelectedUp", "PSModeSelectedOver", "PSModeSelectedDown"
    };
    int current = gs_ui.button_state;
    GSControl *control = &gs_ui.button[current];
    gs_control_show(control, symbols[current], x, y, scale);
    int over = gs_ui.press_kind != 2 && gs_button_hit();
    if (over && !gs_ui.hovering && !gs_ui.captured_click) gs_sort_sound(0);
    gs_ui.hovering = over;
    int next = gs_button_state(gs_mode == 2, over, gs_ui.press_kind == 1);
    if (next != current) {
        gs_control_hide(control);
        gs_ui.button_state = next;
        gs_control_show(&gs_ui.button[next], symbols[next], x, y, scale);
    }
}

static GSCell gs_panel_position(const GSView *view) {
    void *transform = gs_ptr(view->panels[0], 0x60);
    return (GSCell){gs_double(transform, 0x80), gs_double(transform, 0x88)};
}

/* ref_grid is measured in world space, often before the drawer slides in.
   Follow the live panel translation for the fifth button. */
static GSCell gs_grid_origin(const GSView *view) {
    if (view->equipment) return (GSCell){view->left[0], view->bottom[0]};
    GSCell panel = gs_panel_position(view);
    return (GSCell){
        view->left[0] + (panel.x - view->panel_at_capture.x),
        view->bottom[0] + (panel.y - view->panel_at_capture.y)
    };
}

#include "controls.h"

static void gs_ui_update(void) {
    if (!gs_active) return;
    if (!gs_view_live() || !gs_is_open()) {
        gs_hide_all();
        return;
    }
    double s = gs.span[0] / 600.0;
    GSCell origin = gs_grid_origin(&gs);
    GSCell offset = gs.equipment ? equipment_button_offset : house_button_offset;
    double button_x = origin.x + offset.x * s;
    double button_y = gs_page_control_y(origin, origin.y + gs.span[0] + offset.y * s);
    double button_scale = s * GS_BUTTON_SCALE * (gs_control_units() / 32.0);
    gs_page_button(button_x, button_y, button_scale);
    if (gs_mode==2) show_pages(origin, s);
    else hide_pages();
}

static int gs_control_point(GSControl *c, double *output) {
    if (!gs_control_valid(c) || !gs_camera || gs_generation(gs_camera) != gs_camera_generation) return 0;
    double point[2];
    original_mouse_position(gs_camera, point);
    void *clip = gs_ptr(c->renderer, 0x80);
    ((HitLocalPoint)(void *)(game_base + IQ_RVA_HIT_LOCAL_POINT))(c->renderer, output, point, clip, 1.0);
    return isfinite(output[0]) && isfinite(output[1]);
}

static int gs_button_hit(void) {
    double p[2];
    if (!gs_control_point(&gs_ui.button[gs_ui.button_state], p)) return 0;
    return p[0] >= 0.0 && p[0] < 1000.0 && p[1] >= 0.0 && p[1] < 1040.0;
}

static void gs_ref_grid(void *panel, double bounds[4]) {
    struct {
        char data[16];
        uint64_t size;
        uint64_t capacity;
    } key = {"ref_grid", 8, 15};
    ((RefGridBounds)(void *)(game_base + IQ_RVA_REF_GRID_BOUNDS))
        (gs_ptr(panel, 0x50), bounds, &key);
}

static void gs_equipment_bounds(void *owner, double bounds[4]) {
    struct {
        char data[16];
        uint64_t size;
        uint64_t capacity;
    } key = {{0}, 9, 15};
    memcpy(key.data, "inventory", 9);
    ((RefGridBounds)(void *)(game_base + IQ_RVA_REF_GRID_BOUNDS))
        (gs_ptr(owner, 0x40), bounds, &key);
}

/* Same world camera as the native drawer. The toolbar camera covers an empty warehouse. */
static int page_point(double *out) {
    if (gs_mode!=2 || !gs_is_open()) return 0;
    void *camera=NULL;
    if(gs.equipment) {
        if(gs_camera && gs_generation(gs_camera)==gs_camera_generation) camera=gs_camera;
    } else {
        for(int i=0;i<gs.count;++i){
            GSDrawer *d=&gs.drawers[i];
            void *parts[3];
            if(d->side || !d->item_id || !gs_drawer_components(d,parts)) continue;
            camera=gs_ptr(parts[1],0x80);
            if(camera) break;
        }
        if(!camera && gs_camera && gs_generation(gs_camera)==gs_camera_generation) camera=gs_camera;
    }
    if(!camera) return 0;
    double world[2],bounds[4]={0};
    original_mouse_position(camera,world);
    if(gs.equipment) gs_equipment_bounds(gs.owner,bounds);
    else gs_ref_grid(gs.panels[0],bounds);
    out[0]=world[0]-bounds[0];
    if(gs.equipment) out[1]=world[1]-bounds[2];
    else out[1]=gs.height[0]-(world[1]-bounds[2]);
    return isfinite(out[0]) && isfinite(out[1]);
}

static void gs_clear_drag(void) {
    gs_ui.drag_active = 0;
    gs_ui.drag_drawer = NULL;
    gs_ui.drag_ref = (GSReference){0};
    gs_ui.drag_id = 0;
    gs_ui.drag_slot = -1;
    gs_ui.drag_point_valid = 0;
}

#include "input.h"

static void __cdecl gs_update(void *instance) {
    if (!gs_active || gs_house_rebuilding) {
        original_drawer_update(instance);
        return;
    }
    if (gs.equipment) {
        original_drawer_update(instance);
        return;
    }
    /* The initial native build can precede scene activation. The drawer
       supplies its owner even if no sort or grid rebuild has fired yet. */
    if (!gs.owner && !gs_reference_valid(gs_candidate)) {
        gs_candidate = gs_reference(gs_ptr(instance, 0x38));
        gs_candidate_equipment = 0;
    }
    GSDrawer *d = gs_find_in_view(instance);
    if (!d) {
        original_drawer_update(instance);
        gs_ui_refresh();
        return;
    }
    int active = gs_normal_house(gs.owner) && gs_house_active();
    if (d == &gs.drawers[0] && gs_house_activity != (active ? 1 : 2)) {
        gs_house_activity = active ? 1 : 2;
        gs_report(active ? "House inventory active: grid layout resumed."
                         : "House inventory inactive: grid layout suspended.");
    }
    if (!active) {
        original_drawer_update(instance);
        gs_ui_refresh();
        return;
    }
    original_drawer_update(instance);
    if (gs_mode == 2 && gs_opened && d->side == 0 && d->drawer == instance) gs_present_drawer(d);
    gs_ui_refresh();
}

static double *__cdecl gs_mouse_position(void *camera, double *point) {
    double *result = original_mouse_position(camera, point);
    if (gs_active) {
        gs_camera = camera;
        gs_camera_generation = gs_generation(camera);
        gs_ui_refresh();
    }
    return result;
}

static void gs_leave_house_view(void) {
    /* The grid callback is not the only entry to quest mode. Restore the
       tracked geometry before releasing its only native snapshot. */
    gs_restore_native();
    gs_clear_drag();
    gs_ui.captured_click=gs_ui.press_kind=0;
    gs_hide_all();
    gs_opened=0;
    gs_house_activity=0;
    gs_mode=1;
    book_ready=0;
    memset(&gs,0,sizeof gs);
}

static void __cdecl gs_grid(void *owner) {
    if (!gs_active || gs_house_rebuilding) {
        original_grid(owner);
        return;
    }
    /* Native layout calls can poll the mouse or update drawers before the
       new grid is complete. Capture only the finished panel. */
    gs_house_rebuilding=1;
    gs_candidate = gs_reference(owner);
    gs_candidate_equipment = 0;
    if(gs_normal_house(owner)) gs_restore_native();
    else gs_leave_house_view();
    original_grid(owner);
    gs_house_rebuilding=0;
    gs_capture(owner);
}

static int gs_capture_try(void *owner) {
    gs_restore_native();
    memset(&gs_pending, 0, sizeof(gs_pending));
    GSView *v = &gs_pending;
    v->owner = owner;
    v->panels[0] = gs_ptr(owner, 0x38);
    v->panels[1] = gs_ptr(owner, 0x40);
    v->owner_ref = gs_reference(owner);
    for (int side = 0; side < 2; side++) v->panel_refs[side] = gs_reference(v->panels[side]);
    v->scene_ref = gs_reference(gs_ptr(v->panels[0], 0x20));
    void *entity = gs_ptr(v->panels[0], 0x18);
    if (!entity || !gs_ptr(entity, 8)) return 0;
    v->entity_ref = gs_reference(entity);
    v->manager_ref = gs_reference(((void *(__cdecl *)(void *))(void *)(game_base + IQ_RVA_FIND_MANAGER))(entity));
    if (!gs_reference_valid(v->manager_ref)) return 0;
    int n = gs_int(owner, 0x64);
    void **array = gs_ptr(owner, 0x68);
    if (n < 0 || n > GS_MAX_ITEMS || (n && !array)) return 0;
    for (int side = 0; side < 2; side++) {
        int columns = gs_int(owner, 0x50 + side * 4);
        int backgrounds = gs_int(owner, side ? 0x84 : 0x74);
        void **cells = gs_ptr(owner, side ? 0x88 : 0x78);
        if (columns <= 0 || backgrounds <= 0 || backgrounds > GS_MAX_BACKGROUNDS ||
            backgrounds % columns || !cells) return 0;
        v->rows[side] = backgrounds / columns;
        v->native_columns[side] = columns;
        void *first = NULL;
        if (!gs_read(cells, &first, sizeof(first))) return 0;
        void *t0 = gs_ptr(first, 0x40);
        double bounds[4] = {0};
        gs_ref_grid(v->panels[side], bounds);
        double width = bounds[1] - bounds[0];
        if (!isfinite(width) || width <= 0.0 || width > 10000.0) return 0;
        v->left[side] = bounds[0];
        v->bottom[side] = bounds[2];
        v->span[side] = width;
        v->height[side] = bounds[3] - bounds[2];
        if (!(v->height[side] > 0 && v->height[side] < 10000)) return 0;
        v->scale[side] = gs_double(t0, 0x98);
        if (!(v->scale[side] > 0)) return 0;
        if (side) continue;
        v->background_count=backgrounds;
        if (!capture_native_cells(v,cells)) return 0;
        v->item_scale_native=v->native_scale;
    }
    for (int i = 0; i < n; i++) {
        void *drawer = NULL;
        if (!gs_read(array + i, &drawer, sizeof(drawer))) return 0;
        void *panel = gs_ptr(drawer, 0x48);
        int side = panel == v->panels[0] ? 0 : panel == v->panels[1] ? 1 : -1;
        if (side < 0) continue;
        if (v->count >= GS_MAX_ITEMS) return 0;
        GSDrawer *d = &v->drawers[v->count++];
        d->drawer = drawer;
        d->reference = gs_reference(drawer);
        if (!gs_read((unsigned char *)drawer + 0x68, &d->item_id, sizeof(d->item_id))) return 0;
        d->side = side;
        d->ordinal = -1;
        d->rendered = 0;
    }
    v->panel_at_capture = gs_panel_position(v);
    gs = gs_pending;
    gs_house_activity = 0;
    int next[2] = {0, 0};
    for (int i = 0; i < gs.count; i++) {
        GSDrawer *d = &gs.drawers[i];
        if (d->item_id != 0) {
            d->ordinal = next[d->side]++;
            gs.items[d->side]++;
        }
    }
    if (gs_is_open()) {
        sync_storage();
        if(gs_mode==2) gs_apply_grid();
    }
    gs_ui_update();
    static int last_items[2] = {-1, -1};
    static int last_columns[2] = {0, 0};
    if (last_items[0] != gs.items[0] || last_items[1] != gs.items[1] ||
        last_columns[0] != gs.native_columns[0] || last_columns[1] != gs.native_columns[1]) {
        last_items[0] = gs.items[0];
        last_items[1] = gs.items[1];
        last_columns[0] = gs.native_columns[0];
        last_columns[1] = gs.native_columns[1];
        char message[180];
        snprintf(message, sizeof(message), "Grid view: %d storage / %d trash; native columns %d/%d; mode %d.",
                 gs.items[0], gs.items[1], gs.native_columns[0], gs.native_columns[1], gs_mode);
        gs_report(message);
    }
    return 1;
}

static void gs_capture(void *owner) {
    if (!gs_active) return;
    if (gs_house_rebuilding || gs_capturing) return;
    if(!gs_normal_house(owner)) {
        if(gs.owner || gs_opened) gs_leave_house_view();
        return;
    }
    gs_capturing = 1;
    if (!gs_capture_try(owner)) {
        gs_leave_house_view();
    }
    gs_capturing = 0;
}

static int gs_file_matches(const wchar_t *path, const unsigned char expected[32]) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    unsigned char buffer[65536], digest[32];
    DWORD count = 0;
    int ok = 0;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) goto done;
    if (BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0) < 0) goto done;
    for (;;) {
        if (!ReadFile(file, buffer, sizeof(buffer), &count, NULL)) goto done;
        if (!count) break;
        if (BCryptHashData(hash, buffer, count, 0) < 0) goto done;
    }
    if (BCryptFinishHash(hash, digest, sizeof(digest), 0) < 0) goto done;
    ok = memcmp(digest, expected, sizeof(digest)) == 0;
done:
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    return ok;
}

static int gs_image_valid(const wchar_t *path) {
    return path && gs_file_matches(path, EXPECTED_SHA256);
}

__declspec(dllexport) int PagedStorageValidateImageW(const wchar_t *path) {
    return gs_image_valid(path);
}

__declspec(dllexport) const char *PagedStorageVersion(void) {
    return GS_VERSION;
}

__declspec(dllexport) const char *PagedStorageProfileId(void) {
    return "beta-27561992";
}

__declspec(dllexport) const char *PagedStorageGameVersion(void) {
    return IQ_GAME_VERSION;
}

__declspec(dllexport) int PagedStorageMode(void) {
    return gs_active ? gs_mode : 0;
}

#ifndef PS_STEAM_PACKAGE
static int gs_session_marker(void) {
    wchar_t path[MAX_PATH];
    DWORD size = GetModuleFileNameW(own_module, path, MAX_PATH);
    if (!size || size >= MAX_PATH) return 0;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash || (size_t)(slash - path) + 32 >= MAX_PATH) return 0;
    wcscpy(slash + 1, L"PagedStorage.session");
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &info)) return 0;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER current, written;
    current.LowPart = now.dwLowDateTime;
    current.HighPart = now.dwHighDateTime;
    written.LowPart = info.ftLastWriteTime.dwLowDateTime;
    written.HighPart = info.ftLastWriteTime.dwHighDateTime;
    if (current.QuadPart < written.QuadPart ||
        current.QuadPart - written.QuadPart > 300ULL * 10000000ULL)
        return 0;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    char data[16] = {0};
    DWORD received = 0;
    BOOL ok = ReadFile(file, data, sizeof(data), &received, NULL);
    CloseHandle(file);
    return ok && received == 9 && memcmp(data, "page-test", 9) == 0;
}

#endif

static DWORD WINAPI gs_initialize(void *ignored) {
    (void)ignored;
    HMODULE loader = GetModuleHandleW(L"version.dll");
    if (!loader) return 0;
    ApiVersion version = (ApiVersion)(void *)GetProcAddress(loader, "MJ_GetVersion");
    log_message = (ApiLog)(void *)GetProcAddress(loader, "MJ_Log");
    ApiInstall install = (ApiInstall)(void *)GetProcAddress(loader, "MJ_InstallHook");
    if (!version || version() < 3 || !log_message || !install) return 0;
#ifndef PS_STEAM_PACKAGE
    char enabled[4] = {0};
    if ((GetEnvironmentVariableA("PAGED_STORAGE_ENABLE", enabled, sizeof(enabled)) != 1 || enabled[0] != '1') &&
        !gs_session_marker()) {
        gs_report("Inactive: fresh PagedStorage.session marker or PAGED_STORAGE_ENABLE=1 required.");
        return 0;
    }
#endif
    wchar_t image[MAX_PATH];
    DWORD size = GetModuleFileNameW(NULL, image, MAX_PATH);
    if (!size || size >= MAX_PATH || !gs_image_valid(image)) {
        gs_report("Unsupported executable hash; Paged Storage inactive.");
        return 0;
    }
    gs_report("Executable hash matched.");
    game_base = (unsigned char *)GetModuleHandleW(NULL);
    GSHookPlan plan[] = {
        {ITEM_BIND_RVA, EXPECTED_ITEM_BIND_BYTES, (void *)gs_item_bind,
         (void **)&original_item_bind, "PagedStorage.ItemBind"},
        {GRID_RVA, EXPECTED_GRID_BYTES, (void *)gs_grid, (void **)&original_grid, "PagedStorage.Grid"},
        {DRAWER_UPDATE_RVA, EXPECTED_DRAWER_UPDATE_BYTES, (void *)gs_update, (void **)&original_drawer_update,
         "PagedStorage.DrawerUpdate"},
        {MOUSE_EVENT_RVA, EXPECTED_MOUSE_EVENT_BYTES, (void *)gs_mouse, (void **)&original_mouse_event,
         "PagedStorage.Mouse"},
        {ITEM_CLICK_RVA, EXPECTED_ITEM_CLICK_BYTES, (void *)gs_click, (void **)&original_item_click,
         "PagedStorage.Click"},
        {MOUSE_POSITION_RVA, EXPECTED_MOUSE_POSITION_BYTES, (void *)gs_mouse_position,
         (void **)&original_mouse_position, "PagedStorage.MousePosition"},
        {EQUIPMENT_GRID_RVA, EXPECTED_EQUIPMENT_GRID_BYTES, (void *)gs_equipment_grid,
         (void **)&original_equipment_grid, "PagedStorage.EquipmentGrid"},
        {EQUIPMENT_UPDATE_RVA, EXPECTED_EQUIPMENT_UPDATE_BYTES, (void *)gs_equipment_update,
         (void **)&original_equipment_update, "PagedStorage.EquipmentUpdate"},
        {EQUIPMENT_DRAWER_RVA, EXPECTED_EQUIPMENT_DRAWER_BYTES, (void *)gs_equipment_drawer_update,
         (void **)&original_equipment_drawer_update, "PagedStorage.EquipmentDrawer"},
        {EQUIPMENT_BIND_RVA, EXPECTED_EQUIPMENT_BIND_BYTES, (void *)gs_equipment_bind,
         (void **)&original_equipment_bind, "PagedStorage.EquipmentBind"},
    };
    size_t count = sizeof(plan) / sizeof(plan[0]);
    for (size_t i = 0; i < count; i++) {
        if (memcmp(game_base + plan[i].rva, plan[i].expected, 64) != 0) {
            gs_report("Hook entry mismatch; Paged Storage inactive.");
            return 0;
        }
    }
    for (size_t i = 0; i < count; i++) {
        if (!install(plan[i].rva, 0, plan[i].callback, plan[i].original, 50, plan[i].name)) {
            gs_report("Hook installation failed; installed callbacks remain pass-through.");
            return 0;
        }
    }
    for (int i = 0; i < 6; ++i) gs_ui.button[i].layer = 39;
    for(int i=0;i<36;i++) extra_cells[i].layer=38;
    for(int i=0;i<=TAB_ROWS;i++) for(int j=0;j<3;j++) tabs[i][j].layer=40;
    /* Keep all storage overlays in the same camera as the page tabs. */
    counter.layer=full_counter.layer=flash.layer=40;
    gs_active = 1;
    gs_mode = 1;
    gs_report("Paged Storage " GS_VERSION " enabled; ten hooks installed.");
    return 0;
}

static void *__cdecl gs_bootstrap_renderer(void *scene, void *entity, const char *name) {
    if (InterlockedCompareExchange(&initialized, 1, 0) == 0) gs_initialize(NULL);
    return original_renderer(scene, entity, name);
}

static void gs_register_bootstrap(void) {
    HMODULE loader = GetModuleHandleW(L"version.dll");
    if (!loader) return;
    ApiVersion version = (ApiVersion)(void *)GetProcAddress(loader, "MJ_GetVersion");
    ApiInstall install = (ApiInstall)(void *)GetProcAddress(loader, "MJ_InstallHook");
    log_message = (ApiLog)(void *)GetProcAddress(loader, "MJ_Log");
    if (!version || !install || version() < 3) {
        gs_report("Mewjector API v3 or newer is required.");
        return;
    }
    unsigned char *base = (unsigned char *)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE || (DWORD)dos->e_lfanew != (DWORD)EXPECTED_PE_OFFSET) {
        gs_report("Unsupported executable headers; no bootstrap hook installed.");
        return;
    }
    IMAGE_NT_HEADERS64 *pe = (IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        pe->FileHeader.TimeDateStamp != EXPECTED_TIMESTAMP ||
        pe->OptionalHeader.SizeOfImage != EXPECTED_IMAGE_SIZE ||
        pe->OptionalHeader.AddressOfEntryPoint != EXPECTED_ENTRY_POINT) {
        gs_report("Unsupported executable headers; no bootstrap hook installed.");
        return;
    }
    if (memcmp(base + RENDERER_RVA, EXPECTED_RENDERER_BYTES, sizeof(EXPECTED_RENDERER_BYTES)) != 0) {
        gs_report("Renderer entry mismatch or another UI mod copy already loaded; inactive.");
        return;
    }
    if (!install(RENDERER_RVA, 0, (void *)gs_bootstrap_renderer, (void **)&original_renderer, 50,
                 "PagedStorage.Renderer")) {
        gs_report("Renderer startup hook installation failed.");
        return;
    }
    gs_report("Paged Storage " GS_VERSION " loaded; waiting for UI creation.");
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        own_module = instance;
        DisableThreadLibraryCalls(instance);
        gs_register_bootstrap();
    }
    return TRUE;
}

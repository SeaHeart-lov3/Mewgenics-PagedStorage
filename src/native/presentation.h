/* Only the independent sidecar records page order. The native list remains intact. */
static int gs_view_pages(void) {
    return ps_house_pages(&book) + (gs.equipment ? 1 : 0);
}

static int gs_quest_page(int page) {
    return gs.equipment && page == ps_house_pages(&book);
}

#include "recovery.h"

static void save_pages(void) {
    if(!book_ready || gs.equipment || (gs.owner && !gs_normal_house(gs.owner))) return;
    book.enabled=gs_mode==2;
    if(!book_dirty && ps_book_equal(&saved_book,&book)) return;
    if(!ps_normal_layout(&book)) {gs_report("Refused non-storage layout.");return;}
    if(!ps_history(gs_layout_file,&saved_book,&book) || ps_save(&book,gs_layout_file)!=1) {
        gs_layout_error("save pages",GetLastError());
        book_dirty=1;
        return;
    }
    saved_book=book;
    book_dirty=0;
}

static int storage_capacity(void) {
    /* Same operands and cap as the checked 1.2.21765 house layout routine. */
    void *upgrades=gs_ptr(game_base,0x1415cc0);
    void *house=gs_ptr(gs_ptr(game_base,GS_DIRECTOR_RVA),0x5a8);
    int n=3+gs_int(upgrades,0xbc);
    int limit=n*n+gs_int(house,0x114);
    return limit<400 ? limit : 400;
}

static void reveal_tab(void) {
    if(!gs_quest_page(book.current)) {
        if(book.current<tab_first) tab_first=book.current;
        if(book.current>=tab_first+TAB_ROWS) tab_first=book.current-TAB_ROWS+1;
    }
    int end=ps_house_pages(&book)-TAB_ROWS;
    if(tab_first>end) tab_first=end;
    if(tab_first<0) tab_first=0;
}

/* Home supplies the complete inventory. Only the read-only equipment view
   may omit items temporarily. Stale IDs can be reused after an adventure. */
static void gs_sync_items(const PSItem *live, int n, int dest, int reload) {
    int keep_star = !reload && gs_quest_page(book.current);
    ps_sync_view(&book,live,n,dest,reload,gs.equipment);
    if(keep_star) book.current=ps_house_pages(&book);
}

static void sync_storage(void) {
    static int last_trash;
    if(!gs.equipment && !gs_normal_house(gs.owner)) return;
    wchar_t path[MAX_PATH];
    if(!gs_campaign_file(path)) {
        book_ready=0;
        gs_mode=1;
        gs_report("Active campaign unavailable; native storage retained.");
        return;
    }
    int reload=!book_ready || wcscmp(gs_layout_file,path) ||
        gs_layout_owner.pointer!=gs.owner_ref.pointer ||
        gs_layout_owner.generation!=gs.owner_ref.generation;
    if(reload) {
        gs_clear_drag();
        book_ready=0;
        gs_mode=1;
        memset(&book,0,sizeof book);
        int status=ps_load(&book,path);
        if(status<0) {gs_report("Invalid pages file; not overwritten.");return;}
        saved_book=book;
        book_dirty=0;
        tab_first=0;
    }
    PSItem live[GS_MAX_ITEMS];
    int n=0;
    int equipment=gs.equipment;
    if(equipment) {
        int normal_items=0;
        for(int i=0;i<gs.count;i++) {
            GSDrawer *d=&gs.drawers[i];
            if(!d->item_id) continue;
            GSBinding *b=gs_binding(d);
            if(!b) {
                gs_report("Missing item metadata; native view retained.");
                book_ready=0;
                gs_mode=1;
                return;
            }
            live[n++]=(PSItem){b->id,b->type,b->condition,b->quest?1:0};
            if(!b->quest) ++normal_items;
        }
        gs.capacity=storage_capacity();
        gs.items[0]=normal_items;
        gs.items[1]=0;
        gs_sync_items(live,n,0,reload);
    } else {
        for(int i=0;i<gs.count;i++) {
            GSDrawer *d=&gs.drawers[i];
            if(d->side || !d->item_id) continue;
            GSBinding *b=gs_binding(d);
            if(!b) {
                gs_report("Missing item metadata; native view retained.");
                book_ready=0;
                gs_mode=1;
                return;
            }
            live[n++]=(PSItem){b->id,b->type,b->condition,b->quest?1:0};
        }
        gs.capacity=storage_capacity();
        /* Some native transfers rebuild on the next frame, after the click returns. */
        int receiving=!reload && gs_mode==2 && (returning_from_trash ||
            (gs.items[1]<last_trash && n>book.count));
        last_trash=gs.items[1];
        if(n!=gs.items[0] || !ps_inventory_ok(live,n)) {
            gs_report("Incomplete, duplicate or quest inventory. Native view retained.");
            book_ready=0; gs_mode=1; return;
        }
        int restored=reload ? ps_restore_request(path,&book,live,n) : 0;
        if(!restored) gs_sync_items(live,n,receiving?book.current:0,reload);
        if(restored<0 || !ps_same_inventory(&book,live,n)) {
            gs_report("Layout mismatch or recovery failed; original inventory retained.");
            book_ready=0; gs_mode=1; return;
        }
        if(restored>0) {
            saved_book=book;
            gs_report("Manual restore merged with current storage.");
        }
    }
    if(reload) {
        wcscpy(gs_layout_file,path);
        gs_layout_owner=gs.owner_ref;
        gs_mode=book.enabled ? 2 : 1;
        book_ready=1;
    }
    int pages=gs_view_pages();
    if(book.current<0) book.current=0;
    if(book.current>=pages) book.current=pages-1;
    reveal_tab();
    save_pages();
}

/* Pointer coordinates start at the top. House drawers start at the bottom. */
static GSCell gs_pointer_to_grid(const double *p) {
    return (GSCell){p[0], gs.equipment ? p[1] : gs.height[0]-p[1]};
}

static int gs_hit_slot(const double *p) {
    int n=gs.side_length;
    double w=gs.span[0], h=gs.height[0];
    if(n<6 || !(p[0]>=0 && p[0]<w && p[1]>=0 && p[1]<h)) return -1;
    int col=0,row=0;
    while(col+1<n && 2*p[0]>=gs.cells[col].x+gs.cells[col+1].x) col++;
    double y=gs_pointer_to_grid(p).y;
    while(row+1<n) {
        double mid=gs.cells[row*n].y+gs.cells[(row+1)*n].y;
        if(gs.equipment ? 2*y>=mid : 2*y<=mid) row++;
        else break;
    }
    return row*n+col;
}

static GSDrawer *page_occupant(int slot) {
    if(slot<0 || slot>=gs.page_count) return NULL;
    uint64_t id=gs.page_ids[slot];
    if(!id) return NULL;
    for(int i=0;i<gs.count;i++)
        if(gs.drawers[i].item_id==id && (gs.equipment || !gs.drawers[i].side))
            return &gs.drawers[i];
    return NULL;
}

static void gs_restore_native(void) {
    if(!gs.suppressed) return;
    restore_native_cells();
    if(gs.equipment) {
        for(int i=0;i<gs.count;i++) {
            GSDrawer *d=&gs.drawers[i];
            void *parts[3];
            if(d->assigned || !d->item_id || !gs_drawer_components(d,parts) || !parts[0]) continue;
            gs_write_byte(parts[0],0x51,1);
            d->rendered=0;
        }
        gs.suppressed=0;
        return;
    }
    for(int i=0;i<gs.count;i++) {
        GSDrawer *d=&gs.drawers[i];
        void *parts[3];
        if(d->side || !d->item_id || !gs_drawer_components(d,parts)) continue;
        gs_write_byte(parts[0],0x51,1);
        d->rendered=0;
    }
    gs.suppressed=0;
}

static void gs_present_drawer(GSDrawer *d) {
    if(!d->item_id || !gs.suppressed || (gs.equipment && d->assigned)) return;
    void *parts[3];
    if(!gs_drawer_components(d,parts) || !parts[0] || !parts[1] || !parts[2]) return;
    int visible=d->ordinal>=0;
    GSCell pos=visible ? gs.cells[d->ordinal] : (GSCell){-100000,-100000};
    if(visible && gs_ui.drag_active && d->drawer==gs_ui.drag_drawer && gs_ui.drag_point_valid) {
        pos=gs_pointer_to_grid(gs_ui.drag_point);
    }
    if(gs.equipment) {
        double target[]={gs.left[0]+pos.x,gs.bottom[0]+pos.y,gs.item_scale};
        double actual[3]={0};
        int same_target=d->rendered && !memcmp(target,d->rendered_target,sizeof target);
        int moved=same_target && (!gs_read((char*)d->drawer+0xb8,actual,sizeof actual) ||
                                 memcmp(target,actual,sizeof actual));
        if(!same_target || moved){
            memcpy((char*)d->drawer+0xb8,target,sizeof target);
            ((InstantLayout)(void *)(game_base+IQ_RVA_DRAWER_INSTANT_EQUIPMENT))(d->drawer);
            memcpy(d->rendered_target,target,sizeof target);
            d->rendered=1;
        }
        gs_write_byte(parts[0],0x51,(unsigned char)visible);
        return;
    }
    double target[]={pos.x,pos.y,gs.item_scale};
    if(!d->rendered || memcmp(target,d->rendered_target,sizeof target)){
        memcpy((char*)d->drawer+0x78,target,sizeof target);
        ((InstantLayout)(void *)(game_base+IQ_RVA_DRAWER_INSTANT_HOUSE))(d->drawer);
        memcpy(d->rendered_target,target,sizeof target);
        d->rendered=1;
    }
    gs_write_byte(parts[0],0x51,(unsigned char)visible);
}

static void gs_apply_grid(void) {
    if(!book_ready || gs_mode!=2 || (!gs.equipment && gs.owner && !gs_normal_house(gs.owner))) return;
    int equipment=gs.equipment;
    for(int i=0;i<gs.count;i++) {
        GSDrawer *d=&gs.drawers[i];
        if(!equipment && d->side) continue;
        d->ordinal=-1;
    }
    gs.page_count=0;
    if(book.current>=0) {
        for(int j=0;j<book.count && gs.page_count<400;j++) {
            PSEntry *e=&book.entries[j];
            if(e->page!=book.current) continue;
            GSDrawer *match=NULL;
            for(int i=0;i<gs.count;i++) {
                GSDrawer *d=&gs.drawers[i];
                if(equipment) {
                    if(d->item_id==e->item.id) { match=d; break; }
                } else {
                    if(!d->side && d->item_id==e->item.id) { match=d; break; }
                }
            }
            if(!match || match->ordinal>=0) continue;
            int slot=gs.page_count++;
            /* Native equipment slots share the drawer with the inventory.
               Keep its place in the book, but leave its native target alone. */
            if(equipment && match->assigned) {
                gs.page_ids[slot]=0;
                continue;
            }
            gs.page_ids[slot]=match->item_id;
            match->ordinal=slot;
        }
    }
    int count=gs.page_count;
    int n=ps_side(count);
    char info[160];
    snprintf(info,sizeof info,"Page %d/%d: %d items, %dx%d. Total %d/%d.",
        book.current+1,gs_view_pages(),count,n,n,gs.items[0],gs.capacity);
    gs_report(info);
    arrange_native_cells(n);
    gs.suppressed=1;
    for(int i=0;i<gs.count;i++) {
        GSDrawer *d=&gs.drawers[i];
        if(!equipment && d->side) continue;
        d->rendered=0;
        gs_present_drawer(d);
    }
}

static int gs_capture_equip_try(void *owner) {
    gs_restore_native();
    memset(&gs_pending,0,sizeof(gs_pending));
    GSView *v=&gs_pending;
    v->owner=owner;
    v->equipment=1;
    v->panels[0]=owner;
    v->owner_ref=gs_reference(owner);
    v->panel_refs[0]=v->owner_ref;
    void *entity=gs_ptr(owner,0x18);
    if(!entity || !gs_ptr(entity,8)) return 0;
    v->entity_ref=gs_reference(entity);
    v->scene_ref=gs_reference(gs_ptr(entity,8));
    if(!gs_reference_valid(v->scene_ref)) return 0;
    if(gs_int(owner,0x58)!=1) return 0;
    int n=gs_int(owner,0xac);
    int columns=gs_int(owner,0x5c);
    int backgrounds=gs_int(owner,0xbc);
    void **array=gs_ptr(owner,0xb0);
    void **cells=gs_ptr(owner,0xc0);
    if(n<0 || n>GS_MAX_ITEMS || (n && !array) || columns<4 || columns>20 ||
       backgrounds!=columns*columns || backgrounds<=0 || backgrounds>GS_MAX_BACKGROUNDS || !cells)
        return 0;
    double bounds[4]={0};
    gs_equipment_bounds(owner,bounds);
    double width=bounds[1]-bounds[0];
    if(!isfinite(width) || width<=0.0 || width>10000.0) return 0;
    /* Native equipment layout uses the square inventory width for both axes. */
    double height=width;
    v->native_columns[0]=columns;
    v->rows[0]=columns;
    v->left[0]=bounds[0];
    v->bottom[0]=bounds[2];
    v->span[0]=width;
    v->height[0]=height;
    v->scale[0]=4.0/columns;
    v->background_count=backgrounds;
    if(!capture_native_cells(v,cells)) return 0;
    double captured_item_scale=4.0/columns;
    int assigned_count=0, unassigned_count=0;
    for(int i=0;i<n;i++) {
        void *drawer=NULL;
        if(!gs_read(array+i,&drawer,sizeof drawer)) return 0;
        if(!drawer) continue;
        uint64_t id=0;
        if(!gs_read((unsigned char *)drawer+0x58,&id,sizeof id)) return 0;
        if(!id) continue;
        int64_t assigned=((int64_t(__cdecl *)(void*,uint64_t))(void *)(game_base+IQ_RVA_EQUIPMENT_ASSIGNED_LOOKUP))(owner,id);
        if(assigned==-1) ++unassigned_count; else ++assigned_count;
        if(v->count>=GS_MAX_ITEMS) return 0;
        GSDrawer *d=&v->drawers[v->count++];
        d->drawer=drawer;
        d->reference=gs_reference(drawer);
        d->item_id=id;
        d->side=0;
        d->ordinal=-1;
        d->assigned=assigned!=-1;
        d->rendered=0;
    }
    /* The native grid always computes its normal item scale as 4/columns.
       Reading drawers back is unsafe: equipped drawers carry scale 1.0 and a
       repeated native call can observe our own previous page scale. */
    v->item_scale_native=captured_item_scale;
    static int scale_reports;
    if(scale_reports<6) {
        ++scale_reports;
        char trace[128];
        snprintf(trace,sizeof trace,"Equipment scale %.4f (%d equipped, %d free).",captured_item_scale,assigned_count,unassigned_count);
        gs_report(trace);
    }
    gs=gs_pending;
    gs_house_activity=0;
    gs.items[0]=0;
    gs.items[1]=0;
    if(gs_is_open()) {
        sync_storage();
        if(gs_mode==2) gs_apply_grid();
    }
    gs_ui_update();
    char message[180];
    snprintf(message,sizeof(message),"Equipment view: %d drawers, %d backgrounds, mode %d.",
             gs.count,gs.background_count,gs_mode);
    gs_report(message);
    return 1;
}

static void gs_capture_equip(void *owner) {
    if(!gs_active) return;
    if(gs_capturing) return;
    gs_capturing=1;
    if(!gs_capture_equip_try(owner)) {
        gs_opened=0;
        memset(&gs,0,sizeof(gs));
        gs_ui_update();
    }
    gs_capturing=0;
}

static void __cdecl gs_equipment_grid(void *owner) {
    if(!gs_active) {
        original_equipment_grid(owner);
        return;
    }
    gs_candidate=gs_reference(owner);
    gs_candidate_equipment=1;
    gs_restore_native();
    original_equipment_grid(owner);
    gs_capture_equip(owner);
}

static void __cdecl gs_equipment_update(void *owner) {
    original_equipment_update(owner);
    if(!gs_active || !gs.equipment || gs.owner!=owner) return;
    if(gs_view_live() && gs_is_open()) gs_ui_update();
}

static void __cdecl gs_equipment_drawer_update(void *drawer) {
    original_equipment_drawer_update(drawer);
    if(!gs_active || !gs.equipment || gs_mode!=2 || !gs.suppressed) return;
    GSDrawer *d=gs_find_in_view(drawer);
    if(d && !d->assigned && gs_view_live()) gs_present_drawer(d);
}

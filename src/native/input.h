/* Hovering never turns a page. Commit only when the left button is released. */
static void show_current(void) {
    reveal_tab();
    save_pages();
    gs_apply_grid();
    gs_ui_update();
}

static void leave_pages(void) {
    gs_clear_drag();
    gs_mode=1;
    save_pages();
    gs_restore_native();
    if(gs.equipment) {
        original_equipment_grid(gs.owner);
        gs_capture_equip(gs.owner);
        gs_ui_update();
        return;
    }
    original_grid(gs.owner);
    gs_capture(gs.owner);
    for(int i=0;i<gs.count;++i) {
        GSDrawer *d=&gs.drawers[i];
        GSDrawerState snapshot;
        if(!d->side && d->item_id && gs_snapshot(d,&snapshot,0))
            ((InstantLayout)(void*)(game_base+IQ_RVA_DRAWER_INSTANT_HOUSE))(d->drawer);
    }
    gs_ui_update();
}

static void drag_sample(const double *p) {
    gs_ui.drag_point_valid=1;
    memcpy(gs_ui.drag_point,p,sizeof gs_ui.drag_point);
    if(fabs(p[0]-gs_ui.drag_start[0])>gs.span[0]/80 ||
       fabs(p[1]-gs_ui.drag_start[1])>gs.height[0]/80) gs_ui.drag_active=1;
}

static void release_item(void) {
    GSDrawer *d=gs_find_in_view(gs_ui.drag_drawer);
    double p[2];
    int valid=page_point(p) && d && d->item_id==gs_ui.drag_id && d->ordinal==gs_ui.drag_slot &&
              gs_reference_valid(gs_ui.drag_ref);
    if(valid) drag_sample(p);
    int dragging=gs_ui.drag_active;
    gs_clear_drag();
    if(!valid) {
        if(gs_mode==2 && gs_is_open()) gs_apply_grid();
        return;
    }
    int tab=tab_at(p);
    int slot=gs_hit_slot(p);
    if(!dragging && slot==d->ordinal) {
        original_item_click(d->drawer);
        return;
    }
    int changed=0;
    if(dragging && tab>=0 && tab!=book.current)
        changed=ps_drop(&book,d->item_id,tab,-1);
    else if(dragging && slot>=0)
        changed=ps_drop(&book,d->item_id,book.current,slot);
    if(changed) gs_sort_sound(2);
    show_current();
}

static unsigned char __cdecl gs_mouse(void *input, void *event) {
    if(!gs_active) return original_mouse_event(input,event);
    int type=gs_int(event,0);
    double p[2];
    if(type==1026 && gs_ui.captured_click && gs_byte(event,0x18)==1) {
        int kind=gs_ui.press_kind;
        gs_ui.press_kind=gs_ui.captured_click=0;
        if(kind==2 && gs_ui.drag_drawer) release_item();
        else { gs_clear_drag(); gs_ui_update(); }
        return 1;
    }
    if(type==1025 && gs_is_open() && gs_byte(event,0x18)==1) {
        if(gs_button_hit()) {
            gs_ui.captured_click=gs_ui.press_kind=1;
            gs_clear_drag();
            gs_sort_sound(1);
            if(gs_mode==2) leave_pages();
            else {
                sync_storage();
                if(book_ready) {gs_mode=2; show_current();}
            }
            return 1;
        }
        if(page_point(p)) {
            int tab=tab_at(p);
            if(tab>=0) {
                gs_ui.captured_click=1;
                gs_ui.press_kind=3;
                gs_clear_drag();
                gs_sort_sound(1);
                book.current=tab;
                show_current();
                return 1;
            }
            /* The four original sort buttons sit above the grid to the left. */
            double unit=gs.span[0]/600.0;
            if(p[0]>12*unit && p[0]<205*unit && p[1]>-55*unit && p[1]<-5*unit) {
                leave_pages();
                return original_mouse_event(input,event);
            }
            if(gs.equipment) {
                if(gs_quest_page(book.current) && gs_hit_slot(p)>=0) {
                    gs_ui.captured_click=1;
                    gs_ui.press_kind=3;
                    return 1;
                }
                return original_mouse_event(input,event);
            }
            int slot=gs_hit_slot(p);
            if(slot>=0) {
                gs_ui.captured_click=1;
                gs_ui.press_kind=2;
                gs_clear_drag();
                GSDrawer *d=page_occupant(slot);
                if(d) {
                    gs_ui.drag_drawer=d->drawer;
                    gs_ui.drag_ref=d->reference;
                    gs_ui.drag_id=d->item_id;
                    gs_ui.drag_slot=slot;
                    memcpy(gs_ui.drag_start,p,sizeof p);
                    drag_sample(p);
                }
                return 1;
            }
        }
    }
    if(type==1024 && gs_ui.press_kind==2) {
        if(gs_ui.drag_drawer && page_point(p)) {
            drag_sample(p);
            GSDrawer *d=gs_find_in_view(gs_ui.drag_drawer);
            if(d && gs_ui.drag_active) gs_present_drawer(d);
        }
        return 1;
    }
    if(type==1027 && ps_house_pages(&book)>TAB_ROWS && page_point(p) && tab_at(p)>=0) {
        float wheel=0;
        gs_read((char*)event+0x1c,&wheel,sizeof wheel);
        if(gs_int(event,0x20)==1) wheel=-wheel;
        if(wheel<0 && tab_first+TAB_ROWS<ps_house_pages(&book)) ++tab_first;
        if(wheel>0 && tab_first>0) --tab_first;
        gs_ui_update();
        return 1;
    }
    return original_mouse_event(input,event);
}

static void __cdecl gs_click(void *drawer) {
    if(gs_active && !gs.equipment && gs_mode==2 && gs_is_open()) {
        GSDrawer *d=gs_find_in_view(drawer);
        if(d && !d->side) return;
        if(d && d->side && d->item_id) {
            if(storage_full()) {
                flash_until=GetTickCount()+550;
                gs_sort_sound(3);
                gs_ui_update();
                return;
            }
            returning_from_trash=1;
            original_item_click(drawer);
            returning_from_trash=0;
            return;
        }
    }
    original_item_click(drawer);
}

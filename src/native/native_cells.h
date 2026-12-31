/* The house panel animates the native InventoryGridBGBox transforms using
   a list of panel-relative offsets. Change the offsets along with the centers
   and return both to the game before a native rebuild. Equipment panels use
   absolute world coordinates and their own grid bounds. */
typedef struct {
    void *transform;
    uint64_t generation;
    double x,y;
    uint64_t flags;
} PanelTrack;
_Static_assert(sizeof(PanelTrack)==0x28,"panel tracking stride");

static int capture_native_cells(GSView *v,void **cells) {
    uintptr_t first=(uintptr_t)gs_ptr(v->panels[0],0x70);
    uintptr_t end=(uintptr_t)gs_ptr(v->panels[0],0x78);
    PanelTrack tracks[2000];
    int track_count=0;
    if(first && end>first && !((end-first)%sizeof(PanelTrack)) && end-first<=sizeof tracks) {
        if(!gs_read((void*)first,tracks,end-first)) return 0;
        track_count=(int)((end-first)/sizeof(PanelTrack));
    } else if(!v->equipment) return 0;
    for(int i=0;i<v->background_count;i++) {
        NativeCell *cell=&v->background[i];
        void *bg=gs_ptr(cells,i*sizeof(void*));
        void *t=gs_ptr(bg,0x40);
        if(!bg || !t) return 0;
        cell->renderer=gs_reference(bg);
        cell->transform=gs_reference(t);
        cell->visible=gs_byte(bg,0x51);
        cell->scale=(GSCell){gs_double(t,0x98),gs_double(t,0xa0)};
        cell->x=gs_double(t,0x80);
        cell->y=gs_double(t,0x88);
        int k=0;
        while(k<track_count && (tracks[k].transform!=t || tracks[k].generation!=cell->transform.generation)) ++k;
        if(k==track_count) {
            if(!v->equipment) return 0;
            cell->track=-1;
            cell->offset=(GSCell){cell->x,cell->y};
            continue;
        }
        cell->track=k;
        cell->offset=(GSCell){tracks[k].x,tracks[k].y};
    }
    int n0=v->native_columns[0];
    if(n0<2 || v->background_count<2) return 0;
    double step=v->equipment
        ? v->background[1].x-v->background[0].x
        : v->background[1].offset.x-v->background[0].offset.x;
    double extent=v->span[0]-(double)(n0-1)*step;
    double half;
    if(v->equipment) half=v->background[0].x-v->left[0];
    else {
        GSCell panel=gs_panel_position(v);
        half=v->background[0].offset.x-(v->left[0]-panel.x);
    }
    if(!(isfinite(step) && step>0) || !(isfinite(extent) && extent>0) ||
       !(isfinite(half) && half>0) || half>=v->span[0]) return 0;
    v->native_scale=v->background[0].scale.x;
    if(!(isfinite(v->native_scale) && v->native_scale>0)) return 0;
    v->native_extent=extent;
    v->native_half=half;
    return 1;
}

static void place_native_cell(const NativeCell *cell,GSCell panel,GSCell offset,GSCell scale,int visible) {
    if(!gs_reference_valid(cell->renderer) || !gs_reference_valid(cell->transform)) return;
    uintptr_t first=(uintptr_t)gs_ptr(gs.panels[0],0x70);
    uintptr_t end=(uintptr_t)gs_ptr(gs.panels[0],0x78);
    uintptr_t addr=first+sizeof(PanelTrack)*cell->track;
    PanelTrack track;
    if(!first || addr+sizeof track>end || !gs_read((void*)addr,&track,sizeof track) ||
       track.transform!=cell->transform.pointer || track.generation!=cell->transform.generation) return;
    gs_write_double((void*)addr,0x10,offset.x);
    gs_write_double((void*)addr,0x18,offset.y);
    gs_write_double(track.transform,0x80,panel.x+offset.x);
    gs_write_double(track.transform,0x88,panel.y+offset.y);
    gs_write_double(track.transform,0x98,scale.x);
    gs_write_double(track.transform,0xa0,scale.y);
    gs_write_byte(cell->renderer.pointer,0x51,(unsigned char)visible);
}

static void place_equipment_cell(const NativeCell *cell,double x,double y,GSCell scale,int visible) {
    if(!gs_reference_valid(cell->renderer) || !gs_reference_valid(cell->transform)) return;
    if(cell->track>=0) {
        uintptr_t first=(uintptr_t)gs_ptr(gs.panels[0],0x70);
        uintptr_t end=(uintptr_t)gs_ptr(gs.panels[0],0x78);
        uintptr_t addr=first+sizeof(PanelTrack)*(uintptr_t)cell->track;
        PanelTrack track;
        if(first && addr+sizeof track<=end && gs_read((void*)addr,&track,sizeof track) &&
           track.transform==cell->transform.pointer && track.generation==cell->transform.generation) {
            gs_write_double((void*)addr,0x10,cell->offset.x+(x-cell->x));
            gs_write_double((void*)addr,0x18,cell->offset.y+(y-cell->y));
        }
    }
    gs_write_double(cell->transform.pointer,0x80,x);
    gs_write_double(cell->transform.pointer,0x88,y);
    gs_write_double(cell->transform.pointer,0x98,scale.x);
    gs_write_double(cell->transform.pointer,0xa0,scale.y);
    gs_write_byte(cell->renderer.pointer,0x51,(unsigned char)visible);
}

static void hide_extra_cells(void) {
    for(int i=0;i<extra_count;i++) gs_control_hide(&extra_cells[i]);
    extra_count=0;
}

/* An early save can have fewer than 36 renderers. Ask the game to create
   only the shortfall, using its own symbol, scale and render layer. */
static void follow_extra_cells(GSCell origin) {
    if(!gs.background_count) return;
    int missing=gs.side_length*gs.side_length-gs.background_count;
    if(missing<0) missing=0;
    if(missing>36) { gs_report("Page exceeds native storage capacity."); return; }
    for(int i=missing;i<extra_count;i++) gs_control_hide(&extra_cells[i]);
    extra_count=missing;
    for(int i=0;i<missing;i++) {
        GSCell pos=gs.cells[gs.background_count+i];
        gs_control_layer(&extra_cells[i],gs.equipment?30:38);
        gs_control_show(&extra_cells[i],"InventoryGridBGBox",origin.x+pos.x,origin.y+pos.y,gs.cell_scale);
    }
}

static void restore_native_cells(void) {
    hide_extra_cells();
    if(!gs_reference_valid(gs.panel_refs[0])) return;
    if(!gs.equipment && gs.side_length==gs.native_columns[0]) return;
    if(gs.equipment) {
        for(int i=0;i<gs.background_count;i++) {
            const NativeCell *c=&gs.background[i];
            place_equipment_cell(c,c->x,c->y,c->scale,c->visible);
        }
        return;
    }
    GSCell panel=gs_panel_position(&gs);
    /* Track order can change when native controls are added or removed.
       Resolve by transform identity, never write a stale index. */
    uintptr_t first=(uintptr_t)gs_ptr(gs.panels[0],0x70);
    uintptr_t end=(uintptr_t)gs_ptr(gs.panels[0],0x78);
    PanelTrack tracks[2000];
    int count=0;
    if(first && end>first && end-first<=sizeof tracks &&
       (end-first)%sizeof(PanelTrack)==0 && gs_read((void*)first,tracks,end-first))
        count=(int)((end-first)/sizeof(PanelTrack));
    for(int i=0;i<gs.background_count;i++) {
        NativeCell *c=&gs.background[i];
        if(!gs_reference_valid(c->renderer) || !gs_reference_valid(c->transform)) continue;
        int k=c->track;
        if(k<0 || k>=count || tracks[k].transform!=c->transform.pointer ||
           tracks[k].generation!=c->transform.generation) {
            k=0;
            while(k<count && (tracks[k].transform!=c->transform.pointer ||
                  tracks[k].generation!=c->transform.generation)) ++k;
        }
        if(k<count) {
            c->track=k;
            gs_write_double((void*)(first+sizeof(PanelTrack)*k),0x10,c->offset.x);
            gs_write_double((void*)(first+sizeof(PanelTrack)*k),0x18,c->offset.y);
        }
        void *t=c->transform.pointer;
        gs_write_double(t,0x80,panel.x+c->offset.x);
        gs_write_double(t,0x88,panel.y+c->offset.y);
        gs_write_double(t,0x98,c->scale.x);
        gs_write_double(t,0xa0,c->scale.y);
        gs_write_byte(c->renderer.pointer,0x51,c->visible);
    }
}

static void arrange_native_cells(int n) {
    int n0=gs.native_columns[0];
    if(n0<2 || n<2 || !(gs.native_scale>0) ||
       !(gs.native_extent>0) || !(gs.native_half>0)) return;
    int same=!gs.equipment && n==gs.native_columns[0] && gs.background_count==n*n;
    if(same && gs.suppressed && gs.side_length!=n) restore_native_cells();
    gs.side_length=n;
    gs.height[0]=gs.span[0];
    double factor=(double)n0/n;
    gs.cell_scale=gs.native_scale*factor;
    gs.item_scale=gs.item_scale_native>0 ? gs.item_scale_native*factor : gs.cell_scale;
    if(same) {
        /* Leave the complete original grid untouched. Use its actual centers. */
        gs.cell_scale=gs.native_scale;
        gs.item_scale=gs.item_scale_native>0 ? gs.item_scale_native : gs.cell_scale;
        GSCell local={gs.left[0]-gs.panel_at_capture.x,gs.bottom[0]-gs.panel_at_capture.y};
        for(int i=0;i<n*n;i++) {
            GSCell off=gs.background[i].offset;
            gs.cells[i]=(GSCell){off.x-local.x,off.y-local.y};
        }
        return;
    }
    double extent=gs.native_extent*factor, half=gs.native_half*factor;
    double pitch=(gs.span[0]-extent)/(n-1);
    for(int i=0;i<n*n;i++) {
        int col=i%n,row=i/n;
        gs.cells[i]=gs.equipment
            ? (GSCell){half+col*pitch,half+row*pitch}
            : (GSCell){half+col*pitch,gs.height[0]-half-row*pitch};
    }
    if(!gs.background_count) return;
    if(gs.equipment) {
        for(int i=0;i<gs.background_count;i++) {
            NativeCell *c=&gs.background[i];
            if(i>=n*n) {
                if(gs_reference_valid(c->renderer)) gs_write_byte(c->renderer.pointer,0x51,0);
                continue;
            }
            place_equipment_cell(c,gs.left[0]+gs.cells[i].x,gs.bottom[0]+gs.cells[i].y,
                                 (GSCell){gs.cell_scale,gs.cell_scale},1);
        }
        return;
    }
    GSCell panel=gs_panel_position(&gs);
    GSCell local={gs.left[0]-gs.panel_at_capture.x,gs.bottom[0]-gs.panel_at_capture.y};
    for(int i=0;i<gs.background_count;i++) {
        NativeCell *c=&gs.background[i];
        if(i>=n*n) {
            if(gs_reference_valid(c->renderer)) gs_write_byte(c->renderer.pointer,0x51,0);
            continue;
        }
        GSCell offset={local.x+gs.cells[i].x,local.y+gs.cells[i].y};
        place_native_cell(c,panel,offset,(GSCell){gs.cell_scale,gs.cell_scale},1);
    }
}

#include <assert.h>
#include "../src/native/paged_storage.c"

static PSItem items[400];
static void *mock_local(void *renderer,double *out,double *point,void *clip,double factor) {
    (void)clip; (void)factor;
    void *t=gs_ptr(renderer,0x40);
    out[0]=(point[0]-gs_double(t,0x80))*30/gs_double(t,0x98);
    out[1]=(gs_double(t,0x88)-point[1])*30/gs_double(t,0xa0);
    return out;
}
static void full_warning(void) {
    gs.capacity=106;
    gs.items[0]=105;
    assert(!storage_full());
    gs.items[0]=106;
    assert(storage_full());
    unsigned char renderer[0xa0]={0}, t[0xb0]={0};
    void *transform=t;
    flash.renderer=renderer+8;
    flash.reference=gs_reference(flash.renderer);
    memcpy(renderer+8+0x40,&transform,sizeof transform);
    memcpy(renderer+8+0x80,&transform,sizeof transform);
    for(int i=0;i<3;i++) {
        GSCell origin={-25.0+i*6,-10.0+i};
        gs.span[0]=16.69+i;
        double top=origin.y+gs.span[0], out[2];
        show_full_frame(origin,top,gs.span[0]*32/600,mock_local);
        mock_local(flash.renderer,out,(double[]){origin.x,top},NULL,1);
        assert(fabs(out[0])<1e-8 && fabs(out[1])<1e-8);
        mock_local(flash.renderer,out,(double[]){origin.x+gs.span[0],origin.y},NULL,1);
        assert(fabs(out[0]-600)<1e-8 && fabs(out[1]-600)<1e-8);
    }
    memset(&flash,0,sizeof flash);
    memset(&gs,0,sizeof gs);
    puts("Full capacity threshold and warning alignment at three panel positions passed.");
}
static void native_round_trip(void) {
    static unsigned char panel_mem[0x98], parent[0xb0];
    static unsigned char boxes[121][0x90], poses[121][0xc0];
    static PanelTrack tracks[121];
    void *panel=panel_mem+8, *parent_ptr=parent;
    PanelTrack *first=tracks,*end=tracks+121;
    memcpy((char*)panel+0x60,&parent_ptr,sizeof parent_ptr);
    memcpy((char*)panel+0x70,&first,sizeof first);
    memcpy((char*)panel+0x78,&end,sizeof end);
    gs.panels[0]=panel;
    gs.panel_refs[0]=gs_reference(panel);
    gs.native_columns[0]=11;
    gs.span[0]=16.69;
    gs.background_count=121;
    gs.left[0]=-32; gs.bottom[0]=-9;
    gs.panel_at_capture=(GSCell){-30,-10};
    gs_write_double(parent,0x80,-30); gs_write_double(parent,0x88,-10);
    double extent=16.0/11.0, half=8.0/11.0;
    double step=(gs.span[0]-extent)/10.0;
    double offset_x=-2+half, offset_y=1+gs.span[0]-half;
    void *cells[121];
    for(int i=0;i<121;i++){
        void *t=poses[i]+8;
        cells[i]=boxes[i]+8;
        memcpy((char*)cells[i]+0x40,&t,sizeof t);
        gs_write_byte(cells[i],0x51,1);
        gs_write_double(t,0x98,4.0/11); gs_write_double(t,0xa0,4.0/11);
        tracks[i]=(PanelTrack){t,0,offset_x+(i%11)*step,offset_y-(i/11)*step,0};
        gs_write_double(t,0x80,-30+tracks[i].x); gs_write_double(t,0x88,-10+tracks[i].y);
    }
    assert(capture_native_cells(&gs,cells));
    assert(fabs(gs.native_extent-extent)<1e-12 && fabs(gs.native_half-half)<1e-12);
    int sizes[]={11,6,7,10,11};
    for(int pass=0;pass<5;pass++){
        int n=sizes[pass];
        arrange_native_cells(n);
        gs.suppressed=1;
        for(int i=0;i<121;i++){
            assert(gs_byte(cells[i],0x51)==(i<n*n));
            if(i>=n*n) continue;
            double p[]={tracks[i].x+2,gs.height[0]-(tracks[i].y-1)};
            assert(gs_hit_slot(p)==i);
            assert(fabs(gs.cells[i].x+gs.left[0]-gs_double(tracks[i].transform,0x80))<1e-10);
            assert(fabs(gs.cells[i].y+gs.bottom[0]-gs_double(tracks[i].transform,0x88))<1e-10);
            assert(fabs(gs_double(tracks[i].transform,0x98)-gs.cell_scale)<1e-10);
            assert(fabs(42+tracks[i].x-(42-2+gs.cells[i].x))<1e-10);
        }
    }
    memset(&gs,0,sizeof gs);
    puts("Native grid: 11->6->7->10->11 centers, hits, scale, tracking and visibility passed.");
}
static void house_switch_test(void) {
    static unsigned char panel_mem[0x98], parent[0xb0], owner_mem[160];
    static unsigned char boxes[400][0x90], poses[400][0xc0];
    static PanelTrack tracks[400];
    void *panel=panel_mem+8,*pose=parent,*cells[400],*owner=owner_mem+8;
    PanelTrack *first=tracks,*end=tracks+400;
    memcpy((char*)panel+0x60,&pose,sizeof pose);
    memcpy((char*)panel+0x70,&first,sizeof first);
    memcpy((char*)panel+0x78,&end,sizeof end);
    for(int i=0;i<400;i++) {
        void *t=poses[i]+8;
        cells[i]=boxes[i]+8;
        memcpy((char*)cells[i]+0x40,&t,sizeof t);
        gs_write_byte(cells[i],0x51,1);
        gs_write_double(t,0x98,0.2); gs_write_double(t,0xa0,0.2);
        tracks[i]=(PanelTrack){t,0,0.4+i%20,19.6-i/20,0};
    }
    gs_active=1;
    for(int pass=0;pass<12;pass++) {
        owner_mem[8+0x48]=0;
        gs.owner=owner;
        gs.panels[0]=panel;
        gs.panel_refs[0]=gs_reference(panel);
        gs.native_columns[0]=20;
        gs.span[0]=20;
        gs.background_count=400;
        assert(capture_native_cells(&gs,cells));
        arrange_native_cells(6);
        gs.suppressed=1;
        assert(!gs_byte(cells[399],0x51));
        if(pass%2){
            PanelTrack tmp=tracks[0]; tracks[0]=tracks[399]; tracks[399]=tmp;
        }
        owner_mem[8+0x48]=1;
        gs_capture(owner);
        assert(!gs.owner && !gs.suppressed);
        for(int i=0;i<400;i++) {
            assert(gs_byte(cells[i],0x51));
            assert(gs_double(poses[i]+8,0x98)==0.2);
            assert(fabs(gs_double(poses[i]+8,0x80)-(0.4+i%20))<1e-9);
            assert(fabs(gs_double(poses[i]+8,0x88)-(19.6-i/20))<1e-9);
        }
    }
    gs_active=0;
    puts("House 20x20 -> 6x6 -> quest: all 400 cells restored across 12 switches.");
}

static void equipment_round_trip(void) {
    static unsigned char boxes[121][0x90], poses[121][0xc0];
    void *cells[121];
    memset(&gs,0,sizeof gs);
    gs.equipment=1;
    gs.background_count=121;
    gs.native_columns[0]=11;
    gs.span[0]=gs.height[0]=500.566;
    gs.left[0]=-100; gs.bottom[0]=-20;
    gs.item_scale_native=0.5;
    double step=gs.span[0]/11.0, extent=gs.span[0]-10*step, half=extent/2;
    for(int i=0;i<121;i++){
        void *t=poses[i]+8;
        cells[i]=boxes[i]+8;
        memcpy((char*)cells[i]+0x40,&t,sizeof t);
        gs_write_byte(cells[i],0x51,1);
        gs_write_double(t,0x98,4.0/11); gs_write_double(t,0xa0,4.0/11);
        gs_write_double(t,0x80,gs.left[0]+half+(i%11)*step);
        gs_write_double(t,0x88,gs.bottom[0]+half+(i/11)*step);
    }
    assert(capture_native_cells(&gs,cells));
    assert(fabs(gs.native_half-half)<1e-12 && fabs(gs.native_extent-extent)<1e-12);
    assert(gs.native_scale==4.0/11);
    arrange_native_cells(6);
    gs.suppressed=1;
    double f=11.0/6.0;
    double expected_half=half*f, expected_step=(gs.span[0]-extent*f)/5;
    assert(fabs(gs.cell_scale-(4.0/11*f))<1e-12);
    assert(fabs(gs.item_scale-(0.5*f))<1e-12);
    for(int i=0;i<121;i++){
        assert(gs_byte(cells[i],0x51)==(i<36));
        if(i>=36) continue;
        int col=i%6,row=i/6;
        assert(fabs(gs.cells[i].x-(expected_half+col*expected_step))<1e-10);
        assert(fabs(gs.cells[i].y-(expected_half+row*expected_step))<1e-10);
        double p[]={gs.cells[i].x,gs.cells[i].y};
        assert(gs_hit_slot(p)==i);
        void *t=gs_ptr(cells[i],0x40);
        assert(fabs(gs_double(t,0x80)-(gs.left[0]+gs.cells[i].x))<1e-10);
        assert(fabs(gs_double(t,0x88)-(gs.bottom[0]+gs.cells[i].y))<1e-10);
        assert(fabs(gs_double(t,0x98)-gs.cell_scale)<1e-12);
    }
    assert(gs_hit_slot((double[]){-1,0})==-1);
    assert(gs_hit_slot((double[]){0,-1})==-1);
    assert(gs_hit_slot((double[]){gs.span[0],0})==-1);
    GSCell origin={gs.left[0],gs.bottom[0]};
    assert(gs_control_units()==1.0);
    assert(fabs(gs_page_control_y(origin,origin.y+gs.height[0])-origin.y)<1e-12);
    assert(fabs(gs_page_control_y(origin,origin.y)-(origin.y+gs.height[0]))<1e-12);
    gs.equipment=0;
    assert(gs_control_units()==32.0);
    assert(fabs(gs_page_control_y(origin,origin.y+gs.height[0])-(origin.y+gs.height[0]))<1e-12);
    memset(&gs,0,sizeof gs);
    puts("Equipment grid: 32x bounds, captured extent/scale, top-down rows, hits and control orientation passed.");
}
static void populate(int count) {
    gs.count=gs.items[0]=count;
    for(int j=0;j<count;j++) {
        gs.drawers[j].item_id=items[j].id;
        gs.drawers[j].side=0;
    }
    ps_sync(&book,items,count,0,0);
    gs_apply_grid();
}

static void equipment_paging(void) {
    memset(&gs,0,sizeof gs);
    memset(&book,0,sizeof book);
    gs.equipment=1;
    book_ready=1;
    gs_mode=2;
    gs.span[0]=16.69;
    gs.height[0]=16.69;
    gs.left[0]=-20;
    gs.bottom[0]=-5;
    gs.native_columns[0]=11;
    gs.native_scale=4.0/11.0;
    gs.native_extent=16.0/11.0;
    gs.native_half=8.0/11.0;
    PSItem all[5]={{1,10,1,0},{2,10,1,0},{3,10,1,1},{4,10,1,0},{5,10,1,1}};
    assert(ps_sync(&book,all,5,0,0));
    gs.count=5;
    gs.items[0]=3;
    for(int j=0;j<5;j++) {
        gs.drawers[j].item_id=all[j].id;
        gs.drawers[j].side=0;
        gs.drawers[j].ordinal=-1;
    }
    gs_apply_grid();
    assert(gs.page_count==3 && gs.side_length==6);
    assert(gs.drawers[0].ordinal==0 && gs.drawers[1].ordinal==1 &&
           gs.drawers[3].ordinal==2 && gs.drawers[2].ordinal==-1 &&
           gs.drawers[4].ordinal==-1);
    assert(page_occupant(0)==&gs.drawers[0] && page_occupant(1)==&gs.drawers[1] &&
           page_occupant(2)==&gs.drawers[3] && !page_occupant(3));
    PSBook original=book;
    gs.drawers[1].assigned=1;
    gs_apply_grid();
    assert(gs.page_count==3 && !page_occupant(1) && gs.drawers[1].ordinal==-1);
    assert(page_occupant(2)==&gs.drawers[3]);
    book.current=2;
    gs_apply_grid();
    book.current=0;
    gs_apply_grid();
    assert(!page_occupant(1) && ps_book_equal(&book,&original));
    gs.drawers[1].assigned=0;
    gs.drawers[3].assigned=1;
    gs_apply_grid();
    assert(page_occupant(1)==&gs.drawers[1] && !page_occupant(2));
    gs.drawers[3].assigned=0;
    gs_apply_grid();
    assert(page_occupant(2)==&gs.drawers[3] && ps_book_equal(&book,&original));
    assert(ps_house_pages(&book)==2 && ps_equipment_pages(&book)==3);
    book.current=2;
    gs_apply_grid();
    assert(gs.page_count==2 && gs.drawers[2].ordinal==0 && gs.drawers[4].ordinal==1 &&
           gs.drawers[1].ordinal==-1 && page_occupant(0)==&gs.drawers[2]);
    assert(gs_quest_page(book.current) && !gs_quest_page(0) && !gs_quest_page(1));
    assert(!ps_drop(&book,3,0,-1));
    assert(!ps_drop(&book,2,2,-1));
    PSItem equipped[4]={{1,10,1,0},{3,10,1,1},{4,10,1,0},{5,10,1,1}};
    PSBook before=book;
    assert(ps_sync_view(&book,equipped,4,0,0,1)==0);
    assert(ps_book_equal(&book,&before));
    book.current=0;
    gs_apply_grid();
    assert(gs.page_count==3 && page_occupant(0)==&gs.drawers[0] &&
           page_occupant(1)==&gs.drawers[1] && page_occupant(2)==&gs.drawers[3]);
    assert(ps_sync_view(&book,all,5,0,0,1)==0);
    gs_apply_grid();
    assert(gs.page_count==3 && page_occupant(0)==&gs.drawers[0] &&
           page_occupant(1)==&gs.drawers[1] && page_occupant(2)==&gs.drawers[3]);
    memset(&book,0,sizeof book);
    memset(&gs,0,sizeof gs);
    puts("Equipment paging: every item keeps its slot, page restore and quest lock passed.");
}

static void equipment_layout_read_only(void) {
    wchar_t path[1024];
    DWORD len=GetTempPathW(1024,path);
    assert(len>0 && len<900);
    wcscat(path,L"PagedStorage-test-layout.ini");

    memset(&gs,0,sizeof gs);
    memset(&book,0,sizeof book);
    PSBook disk;
    PSItem all[4]={{1,10,1,0},{2,10,1,0},{3,10,1,1},{4,10,1,0}};
    assert(ps_sync(&book,all,4,0,0));
    assert(ps_pages(&book)>1);
    disk=book;
    assert(ps_save(&disk,path));

    book.current=1;
    book.enabled=1;
    book_dirty=1;
    gs.equipment=1;
    gs_mode=2;
    book_ready=1;
    wcscpy(gs_layout_file,path);
    save_pages();
    PSBook loaded;
    assert(ps_load(&loaded,path));
    assert(ps_book_equal(&loaded,&disk));
    assert(book.current==1 && book.enabled==1 && book_dirty==1);

    gs.equipment=0;
    /* A native quest view must not replace the home layout, even empty. */
    unsigned char owner[128]={0};
    gs.owner=owner;
    owner[0x48]=1;
    assert(!gs_normal_house(owner));
    save_pages();
    assert(ps_load(&loaded,path)==1 && ps_book_equal(&loaded,&disk));
    owner[0x48]=0;
    assert(gs_normal_house(owner));
    saved_book=disk;
    ps_sync(&book,(PSItem[]){{1,10,1,0},{2,10,1,0},{4,10,1,0}},3,0,1);
    save_pages();
    assert(ps_load(&loaded,path));
    assert(ps_book_equal(&loaded,&book));
    assert(book_dirty==0);
    assert(_wremove(path)==0);
    memset(&book,0,sizeof book);
    memset(&gs,0,sizeof gs);
    puts("Equipment layout save is read-only; house layout save still works.");
}

static void home_after_adventure(void) {
    memset(&gs,0,sizeof gs);
    memset(&book,0,sizeof book);
    gs_mode=2;
    book_ready=1;
    gs.span[0]=gs.height[0]=16.69;
    gs.native_columns[0]=11;
    gs.native_scale=4.0/11;
    gs.native_extent=16.0/11;
    gs.native_half=8.0/11;
    PSItem live[103];
    for(int i=0;i<103;i++) live[i]=(PSItem){i+1,1000+i,1,0};
    /* Four expired rows reuse IDs of later, unrelated items. */
    int holes[]={13,19,74,79};
    int k=0,h=0;
    book.count=107;
    for(int i=0;i<107;i++) {
        PSEntry *e=&book.entries[i];
        e->page=i<88 ? 0 : 1;
        if(h<4 && i==holes[h]) {
            e->item=(PSItem){81+h,2000+h,1,0};
            h++;
        } else e->item=live[k++];
    }
    gs.count=103;
    for(int i=0;i<103;i++) gs.drawers[i].item_id=live[i].id;
    gs_sync_items(live,103,0,1);
    assert(book.count==103 && ps_count(&book,0)==84 && ps_count(&book,1)==19);
    gs_apply_grid();
    assert(gs.page_count==84);
    for(int i=0;i<84;i++) assert(page_occupant(i)==&gs.drawers[i] && gs.drawers[i].ordinal==i);
    PSBook clean=book;
    gs_sync_items(live,103,0,1);
    assert(ps_book_equal(&book,&clean));
    gs_sync_items(live+1,102,0,0);
    assert(book.count==102 && ps_at(&book,0,0)==2);
    gs_sync_items(NULL,0,0,1);
    assert(!book.count && ps_pages(&book)==1);
    memset(&gs,0,sizeof gs);
    puts("Home sync: expired rows, reused IDs, compact grid and empty inventory passed.");
}

static void pinned_quest_tab(void) {
    memset(&gs,0,sizeof gs);
    gs.span[0]=600;
    double star[]={TAB_X+20,TAB_Y-TAB_STEP+20};
    int counts[]={1,9,10,11,12,401};
    for(int k=0;k<6;k++) for(int quest=0;quest<=1;quest++) {
        int pages=counts[k];
        memset(&book,0,sizeof book);
        for(int i=0;i<pages-1;i++)
            book.entries[book.count++]=(PSEntry){{i+1,42,1,0},i};
        if(quest) {
            book.entries[book.count++]=(PSEntry){{900,82,1,1},pages};
            book.quest_page=pages+1;
        }
        gs.equipment=1;
        assert(gs_view_pages()==pages+1 && gs_quest_page(pages));
        for(int first=0;first==0 || first+TAB_ROWS<=pages;first++) {
            tab_first=first;
            book.current=tab_at(star);
            assert(book.current==pages);
            reveal_tab();
            assert(tab_first==first && tab_at(star)==pages);
            for(int i=0;i<TAB_ROWS;i++) {
                double pt[]={TAB_X+20,TAB_Y+i*TAB_STEP+20};
                assert(tab_at(pt)==(first+i<pages ? first+i : -1));
            }
        }
        gs.equipment=0;
        assert(tab_at(star)==-1 && gs_view_pages()==pages);
    }
    tab_first=0;
    memset(&book,0,sizeof book);
    puts("Pinned quest tab: 1..401 numeric pages, scroll, empty and home cases passed.");
}

static int native_quest_calls;
static void __cdecl mock_quest_grid(void *owner) {
    assert(!gs_normal_house(owner));
    native_quest_calls++;
}

static void recovery_test(void) {
    wchar_t temp[MAX_PATH],path[MAX_PATH],request[MAX_PATH+40],snapshot[MAX_PATH+40];
    assert(GetTempPathW(MAX_PATH,temp));
    assert(GetTempFileNameW(temp,L"PSR",0,path));
    swprintf(request,MAX_PATH+40,L"%ls.restore",path);
    PSBook old={0},current={0},disk;
    PSItem prev[]={{1,50,1,0},{2,50,2,0},{3,33,0,0},{4,22,1,0}};
    assert(ps_sync(&old,prev,4,0,0));
    assert(ps_drop(&old,4,1,-1));
    assert(ps_save(&old,request));
    PSItem now[]={{4,50,2,0},{12,22,0,0},{13,90,1,0},{15,50,1,0},{16,50,3,0}};
    assert(ps_sync(&current,now,5,0,0));
    assert(ps_save(&current,path));
    PSItem invalid[]={{7,2,1,0},{7,3,0,0}};
    assert(ps_restore_request(path,&current,invalid,2)==-1);
    assert(ps_restore_request(path,&current,NULL,0)==-1);
    assert(ps_load(&disk,path)==1 && ps_book_equal(&disk,&current));
    assert(ps_restore_request(path,&current,now,5)==1);
    assert(ps_same_inventory(&current,now,5));
    assert(ps_at(&current,0,0)==15 && ps_at(&current,0,1)==4);
    assert(ps_at(&current,1,0)==12 && ps_at(&current,2,0)==13 && ps_at(&current,2,1)==16);
    assert(ps_load(&disk,path)==1 && ps_book_equal(&disk,&current));
    assert(!ps_restore_request(path,&current,now,5));
    for(int i=0;i<12;i++){
        PSBook next=current;
        next.entries[0].item.condition++;
        assert(ps_history(path,&current,&next));
        current=next;
    }
    for(int i=0;i<=10;i++) {
        swprintf(snapshot,MAX_PATH+40,L"%ls.history-%d",path,i);
        assert(ps_load(&disk,snapshot)==(i<10));
        if(i<10) assert(DeleteFileW(snapshot));
    }
    /* Run the real hook against the native quest-mode discriminator. */
    unsigned char owner[160]={0};
    void *obj=owner+16;
    owner[16+0x48]=1;
    gs_active=gs_opened=book_ready=1;
    gs_mode=2;
    gs_ui.drag_active=gs_ui.captured_click=1;
    original_grid=mock_quest_grid;
    book=old;
    gs_grid(obj);
    assert(native_quest_calls==1 && !gs_opened && !book_ready && !gs_ui.drag_active &&
           !gs_ui.captured_click && !gs.owner && ps_book_equal(&book,&old));
    gs_candidate=(GSReference){0};
    gs_active=0;
    original_grid=NULL;
    assert(DeleteFileW(path));
    puts("Quest bypass, manual recovery, reused IDs, duplicate items, changed condition and 10 snapshots passed.");
}

int main(void) {
    recovery_test();
    pinned_quest_tab();
    home_after_adventure();
    full_warning();
    native_round_trip();
    house_switch_test();
    equipment_round_trip();
    book_ready=1;
    gs_mode=2;
    gs.span[0]=16.69;
    gs.native_columns[0]=11;
    gs.native_scale=4.0/11.0;
    gs.native_extent=16.0/11.0;
    gs.native_half=8.0/11.0;
    for(int j=0;j<400;j++) items[j]=(PSItem){j+1,j+7,1,0};
    for(int n=0;n<=400;n++) {
        populate(n);
        assert(gs.side_length>=6 && gs.side_length<=20);
        for(int j=0;j<gs.side_length*gs.side_length;j++){
            double p[]={gs.cells[j].x,gs.height[0]-gs.cells[j].y};
            assert(gs_hit_slot(p)==j);
            GSCell drag=gs_pointer_to_grid(p);
            assert(fabs(drag.y-gs.cells[j].y)<1e-10 && drag.x==gs.cells[j].x);
            p[1]+=0.1;
            assert(fabs(gs_pointer_to_grid(p).y-(drag.y-0.1))<1e-10);
            GSDrawer *d=page_occupant(j);
            if(j<n) assert(d && d->item_id==(uint64_t)j+1 && d->ordinal==j);
            else assert(!d);
        }
    }
    memset(&book,0,sizeof book);
    populate(37);
    assert(gs.side_length==7);
    double s=gs.span[0]/600;
    double tab[]={s*(TAB_X+20),s*(TAB_Y+TAB_STEP+20)};
    assert(tab_at(tab)==1 && book.current==0);
    assert(ps_drop(&book,1,tab_at(tab),-1));
    gs_apply_grid();
    assert(gs.drawers[0].ordinal==-1 && gs.side_length==6 && ps_pages(&book)==3);
    assert(page_occupant(0)==&gs.drawers[1]);
    book.current=1;gs_apply_grid();
    assert(page_occupant(0)==&gs.drawers[0] && gs.drawers[1].ordinal==-1);
    book.current=2;gs_apply_grid();
    assert(!page_occupant(0) && gs.side_length==6);
    assert(ps_sync(&book,items,38,book.current,0));
    assert(ps_at(&book,2,0)==38 && ps_pages(&book)==4);
    memset(&book,0,sizeof book);populate(400);
    for(int i=1;i<400;i++) assert(ps_drop(&book,i,i,-1));
    assert(ps_pages(&book)==401);
    book.current=400; reveal_tab();
    assert(tab_first==391);
    assert(tab_at(tab)==392);
    assert(ps_at(&book,0,0)==400);
    puts("Paged UI: 0..400 items, cell hits, hidden items, cross-page drops, trash return and tab scrolling passed.");
    equipment_paging();
    equipment_layout_read_only();
    return 0;
}

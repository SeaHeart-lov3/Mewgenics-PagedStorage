/* SWF paper tabs use the installed game's Edmundm font. */
static void label(GSControl *c, const wchar_t *text) {
    if(!wcscmp(c->label,text) || !gs_control_valid(c)) return;
    void *clip=gs_ptr(c->renderer,0x80);
    if(!clip) return;
    typedef struct {char data[16]; uint64_t size,capacity;} Text;
    typedef void *(__cdecl *FindChild)(void*,void*);
    typedef void *(__cdecl *MakeWide)(void*,const wchar_t*,size_t);
    typedef void (__cdecl *SetText)(void*,void*,unsigned char,unsigned char);
    Text key={"value",5,15}, value={{0},0,7};
    void *child=((FindChild)(void*)(game_base+IQ_RVA_CLIP_CHILD))(clip,&key);
    if(!child) return;
    ((MakeWide)(void*)(game_base+IQ_RVA_WSTRING_CONSTRUCT))(&value,text,wcslen(text));
    ((SetText)(void*)(game_base+IQ_RVA_TEXT_SET))(child,&value,0,0);
    wcscpy(c->label,text);
}

enum { TAB_X=606,TAB_Y=126,TAB_STEP=47,TAB_WIDTH=45 };

/* Native fixed-size controls need 32x world scale in house storage; the
   equipment panel is already 32x larger and uses unit scale. */
static double gs_control_units(void) {
    return gs.equipment?1.0:32.0;
}

/* Page controls are laid out in house-like y-up grid units. Equipment's
   InventoryScreen2 transforms use the opposite y direction. */
static double gs_page_control_y(GSCell origin,double y) {
    return gs.equipment?2.0*origin.y+gs.height[0]-y:y;
}

/* The extra control sits one step above the scrolling numeric strip. */
static int tab_page(int row) {
    int count=ps_house_pages(&book);
    if(row==TAB_ROWS) return gs.equipment ? count : -1;
    return tab_first+row<count ? tab_first+row : -1;
}

static int tab_at(const double *p) {
    double s=gs.span[0]/600.0;
    double x=p[0]/s-TAB_X, y=p[1]/s-TAB_Y;
    if(!(x>=0 && x<TAB_WIDTH && y>=-TAB_STEP && y<TAB_STEP*TAB_ROWS)) return -1;
    return tab_page(y<0 ? TAB_ROWS : (int)(y/TAB_STEP));
}

static int storage_full(void) {
    return gs.capacity>0 && gs.items[0]>=gs.capacity;
}

/* Fit the 600-unit warning to the live grid using the game's own inverse
   transform, independent of UI scale and of the current page's row count. */
static void show_full_frame(GSCell origin,double top,double scale,HitLocalPoint local) {
    double y0=gs.equipment?origin.y:top;
    double y1=gs.equipment?origin.y+gs.height[0]:origin.y;
    gs_control_show(&flash,"PSFull",origin.x,y0,scale);
    if(!gs_control_valid(&flash)) return;
    void *clip=gs_ptr(flash.renderer,0x80);
    void *transform=gs_ptr(flash.renderer,0x40);
    if(!clip || !transform) return;
    double a[2]={origin.x,y0}, b[2]={origin.x+gs.span[0],y1};
    double start[2], end[2];
    local(flash.renderer,start,a,clip,1.0);
    local(flash.renderer,end,b,clip,1.0);
    gs_write_double(transform,0x98,scale*(end[0]-start[0])/600.0);
    gs_write_double(transform,0xa0,scale*(end[1]-start[1])/600.0);
}

static void show_pages(GSCell origin,double s) {
    if(!gs.suppressed) {hide_pages();return;}
    double top=origin.y+gs.height[0];
    double scale=s*gs_control_units();
    follow_extra_cells(origin);
    double p[2];
    int hovered=page_point(p)?tab_at(p):-1;
    if(hovered>=0 && hovered!=tab_hover && !gs_ui.captured_click) gs_sort_sound(0);
    tab_hover=hovered;
    const char *symbols[]={"PSTab","PSActive","PSTarget","PSStarTab","PSStarActive","PSStarTarget"};
    wchar_t buffer[24];
    for(int i=0;i<=TAB_ROWS;i++) {
        int page=tab_page(i);
        int state=page==book.current?1:page==hovered?2:0;
        for(int j=0;j<3;j++) if(j!=state || page<0) gs_control_hide(&tabs[i][j]);
        if(page<0) continue;
        int star=i==TAB_ROWS;
        GSControl *tab=&tabs[i][state];
        double ty=gs_page_control_y(origin,top-(TAB_Y+(star?-1:i)*TAB_STEP)*s);
        gs_control_show(tab,symbols[state+(star?3:0)],origin.x+TAB_X*s,ty,scale);
        if(star) continue;
        swprintf(buffer,24,L"%d",page+1);
        label(tab,buffer);
    }
    int full=storage_full();
    GSControl *count=full?&full_counter:&counter;
    gs_control_hide(full?&counter:&full_counter);
    double count_y=gs_page_control_y(origin,origin.y-4*s);
    gs_control_show(count,full?"PSCountFull":"PSCount",origin.x,count_y,scale);
    swprintf(buffer,24,full?L"%d / %d  已满":L"%d / %d",gs.items[0],gs.capacity);
    label(count,buffer);
    if(full && flash_until && (LONG)(flash_until-GetTickCount())>0)
        show_full_frame(origin,top,scale,(HitLocalPoint)(void*)(game_base+IQ_RVA_HIT_LOCAL_POINT));
    else { flash_until=0; gs_control_hide(&flash); }
}

/* Paged Storage: private layout files, never open the game's SQLite database. */
#define GS_DIRECTOR_RVA 0x1415f50
#define GS_SAVE_NAME_OFFSET 0x548
typedef struct {
    void *drawer;
    uint64_t generation, id, type;
    int condition;
    int quest;
} GSBinding;

static GSBinding gs_bindings[GS_COORD_LIMIT];
static unsigned gs_next_binding;
static void (__cdecl *original_item_bind)(void *, void *);
static void (__cdecl *original_equipment_bind)(void *, void *);
static wchar_t gs_layout_file[MAX_PATH];
static GSReference gs_layout_owner;
static PSBook book, saved_book;
static int book_ready, book_dirty, tab_first, returning_from_trash;
static uint64_t gs_key(uint64_t h, const char *s) {
    do { h = (h ^ (unsigned char)*s) * UINT64_C(1099511628211); } while (*s++);
    return h;
}

static int gs_native_string(const void *p, char *dest, size_t capacity) {
    struct { char bytes[16]; uint64_t length, capacity; } s;
    if (!gs_read(p, &s, sizeof s) || s.length > s.capacity || s.length >= capacity) return 0;
    const void *data = s.capacity < 16 ? (const void *)s.bytes : gs_ptr(&s, 0);
    if (s.length && !gs_read(data, dest, (size_t)s.length)) return 0;
    dest[s.length] = 0;
    return 1;
}

static int gs_property_bool(void *definition, const char *name) {
    struct { char data[16]; uint64_t size, capacity; } key;
    size_t length = strlen(name);
    if (!definition || length > 15) return 0;
    memset(&key, 0, sizeof key);
    memcpy(key.data, name, length + 1);
    key.size = length;
    key.capacity = 15;
    /* Beta equipment bind calls 0x962160(definition, key) for definition
       properties (kind/set/etc.); 0x962260 maps item key -> definition. */
    void *value = ((void *(__cdecl *)(void *, void *))(void *)(game_base + IQ_RVA_PROPERTY_LOOKUP))
        (definition, &key);
    int type = gs_int(value, 0xa8);
    if (type == 0) return 0;
    if (type != 5) return 0;
    unsigned char flag = 0;
    if (!gs_read((unsigned char *)value + 0x60, &flag, 1)) return 0;
    return flag != 0;
}

static int gs_item_quest(void *item) {
    if (!game_base || !item) return 0;
    void *manager = gs_ptr(game_base, IQ_RVA_MANAGER_GLOBAL);
    if (!manager) return 0;
    void *definition = ((void *(__cdecl *)(void *, void *))(void *)(game_base + IQ_RVA_PROPERTY_LOOKUP))
        ((unsigned char *)manager + 0x5b8, (unsigned char *)item + 8);
    return gs_property_bool(definition, "quest_item");
}

/* The drawer ID identifies a live object, not its identity across reloads.
   Snapshot both native item strings while the binding is valid. */
static void gs_item_bind_record(void *drawer, void *item) {
    if (!gs_active || !item) return;
    uint64_t id;
    char name[512], variant[1024];
    if (!gs_read(item, &id, sizeof id) || !id ||
        !gs_native_string((char *)item+8, name, sizeof name) || !name[0] ||
        !gs_native_string((char *)item+0x28, variant, sizeof variant)) return;
    uint64_t type = gs_key(gs_key(UINT64_C(14695981039346656037), name), variant);
    GSBinding *b = NULL;
    for (int i=0; i<GS_COORD_LIMIT; ++i) {
        if (gs_bindings[i].drawer == drawer) { b=&gs_bindings[i]; break; }
    }
    if (!b) b=&gs_bindings[gs_next_binding++ % GS_COORD_LIMIT];
    int quest = gs_item_quest(item);
    *b = (GSBinding){drawer, gs_generation(drawer), id, type, gs_int(item,0x5c), quest};
}

static void __cdecl gs_item_bind(void *drawer, void *item) {
    original_item_bind(drawer, item);
    gs_item_bind_record(drawer, item);
}

static void __cdecl gs_equipment_bind(void *drawer, void *item) {
    original_equipment_bind(drawer, item);
    gs_item_bind_record(drawer, item);
}

static GSBinding *gs_binding(const GSDrawer *d) {
    for (int i=0; i<GS_COORD_LIMIT; ++i) {
        GSBinding *b=&gs_bindings[i];
        if (b->drawer==d->drawer && b->id==d->item_id && b->generation==d->reference.generation)
            return b;
    }
    return NULL;
}

static void gs_layout_error(const char *action, DWORD error) {
    char msg[180];
    snprintf(msg,sizeof msg,"Paged Storage: %s failed (error %lu). Layout not written.",action,(unsigned long)error);
    gs_report(msg);
}

static int gs_campaign_file(wchar_t path[MAX_PATH]) {
    char name[1024];
    void *director=gs_ptr(game_base,GS_DIRECTOR_RVA);
    if (!director || !gs_native_string((char *)director+GS_SAVE_NAME_OFFSET,name,sizeof name)) return 0;
    const char *base=name;
    for (const char *p=name; *p; ++p) if (*p=='/' || *p=='\\') base=p+1;
    const char *slot=!strncmp(base,"steam",5) ? base+5 : base;
    if (strlen(slot)!=14 || strncmp(slot,"campaign",8) || strcmp(slot+10,".sav") ||
        slot[8]<'0' || slot[8]>'9' || slot[9]<'0' || slot[9]>'9') return 0;
    DWORD len=GetModuleFileNameW(own_module,path,MAX_PATH);
    if (!len || len>=MAX_PATH) return 0;
    wchar_t *slash=wcsrchr(path,L'\\');
    if (!slash || slash-path > MAX_PATH-70) return 0;
    wcscpy(slash+1,L"PagedStorageLayouts");
    if (!CreateDirectoryW(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) {
        gs_layout_error("create layout directory", GetLastError());
        return 0;
    }
    uint64_t key=gs_key(UINT64_C(14695981039346656037),name);
    wchar_t suffix[52];
    swprintf(suffix,52,L"\\campaign%02d-%016llx.pages",(slot[8]-'0')*10+slot[9]-'0',(unsigned long long)key);
    wcscat(path,suffix);
    return 1;
}

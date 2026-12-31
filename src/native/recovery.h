/* Recovery operates only on layout sidecars. The game owns all live items. */
static int ps_inventory_ok(const PSItem *live,int n) {
    if(n<0 || n>400 || (n && !live)) return 0;
    for(int i=0;i<n;i++) {
        if(!live[i].id || !live[i].type || live[i].quest) return 0;
        for(int j=0;j<i;j++) if(live[j].id==live[i].id) return 0;
    }
    return 1;
}

static int ps_normal_layout(const PSBook *b) {
    if(!ps_valid(b) || b->quest_page || b->count>400) return 0;
    for(int i=0;i<b->count;i++) {
        if(b->entries[i].item.quest) return 0;
        for(int j=0;j<i;j++)
            if(b->entries[j].item.id==b->entries[i].item.id) return 0;
    }
    return 1;
}

static int ps_same_inventory(const PSBook *b,const PSItem *live,int n) {
    if(b->count!=n || !ps_normal_layout(b) || !ps_inventory_ok(live,n)) return 0;
    for(int i=0;i<n;i++) {
        int j=0;
        while(j<n && !ps_item_equal(&b->entries[j].item,&live[i])) j++;
        if(j==n) return 0;
    }
    return 1;
}

/* Keep ten pre-change snapshots per campaign. Page selection and mode
   switches do not evict useful snapshots. */
static int ps_history(const wchar_t *path,const PSBook *old,const PSBook *next) {
    if(!old->count || !ps_normal_layout(old)) return 1;
    int changed=old->count!=next->count;
    for(int i=0;!changed && i<old->count;i++)
        changed=!ps_entry_equal(&old->entries[i],&next->entries[i]);
    if(!changed) return 1;
    wchar_t file[MAX_PATH+40];
    int slot=0;
    FILETIME oldest={0};
    for(int i=0;i<10;i++) {
        swprintf(file,MAX_PATH+40,L"%ls.history-%d",path,i);
        WIN32_FILE_ATTRIBUTE_DATA info;
        if(!GetFileAttributesExW(file,GetFileExInfoStandard,&info)) {
            if(GetLastError()!=ERROR_FILE_NOT_FOUND) return 0;
            slot=i;break;
        }
        if(!i || CompareFileTime(&info.ftLastWriteTime,&oldest)<0) {
            oldest=info.ftLastWriteTime;slot=i;
        }
    }
    swprintf(file,MAX_PATH+40,L"%ls.history-%d",path,slot);
    return ps_save(old,file);
}

/* Only Restore.bat creates a request. Reconcile against an ordinary home
   snapshot before committing it. No backup ID is ever passed to the game. */
static int ps_restore_request(const wchar_t *path,PSBook *current,const PSItem *live,int n) {
    wchar_t pending[MAX_PATH+40],claimed[MAX_PATH+40];
    swprintf(pending,MAX_PATH+40,L"%ls.restore",path);
    swprintf(claimed,MAX_PATH+40,L"%ls.applying",path);
    PSBook merged;
    int status=ps_load(&merged,pending);
    if(!status) return 0;
    if(status<0 || !n || !ps_inventory_ok(live,n) || !merged.count ||
       !ps_normal_layout(&merged)) return -1;
    /* An oversized destination clamps to the trailing empty page, even
       when entire old categories vanish during matching. */
    ps_sync(&merged,live,n,PS_MAX_ENTRIES,1);
    merged.enabled=1;
    if(!ps_same_inventory(&merged,live,n)) return -1;
    if(!ps_history(path,current,&merged)) return -1;
    if(!MoveFileExW(pending,claimed,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return -1;
    if(!ps_save(&merged,path)) {
        MoveFileExW(claimed,pending,MOVEFILE_WRITE_THROUGH);
        return -1;
    }
    *current=merged;
    DeleteFileW(claimed);
    return 1;
}

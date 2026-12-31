#include "../src/native/pages.h"
#include <stdio.h>
#include <stddef.h>

static int failures;

static void check(int cond, const char *name) {
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

static int book_same(const PSBook *a, const PSBook *b) {
    if (a->count != b->count || a->current != b->current ||
        a->enabled != b->enabled || a->quest_page != b->quest_page)
        return 0;
    for (int i = 0; i < a->count; ++i) {
        if (a->entries[i].page != b->entries[i].page) return 0;
        if (!ps_item_equal(&a->entries[i].item, &b->entries[i].item)) return 0;
    }
    return 1;
}

static void test_basic(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    check(ps_pages(&b) == 1, "zero pages");
    check(ps_count(&b, 0) == 0, "zero count");
    check(ps_at(&b, 0, 0) == 0, "zero at");
    check(ps_side(0) == 6 && ps_side(1) == 6 && ps_side(36) == 6, "side min 6");
    check(ps_side(37) == 7 && ps_side(49) == 7 && ps_side(50) == 8, "side ceil sqrt");

    PSItem items[5] = {{1, 10, 1, 0}, {2, 10, 1, 0}, {3, 20, 2, 0},
                       {4, 20, 2, 0}, {5, 30, 1, 0}};
    check(ps_sync(&b, items, 5, 99, 0) == 1, "initial sync changes");
    check(b.count == 5 && ps_pages(&b) == 2, "initial page count");
    check(ps_count(&b, 0) == 5 && ps_count(&b, 1) == 0, "initial all on page 0");
    check(ps_at(&b, 0, 0) == 1 && ps_at(&b, 0, 4) == 5 && ps_at(&b, 0, 5) == 0,
          "initial order and bounds");
    check(ps_sync(&b, items, 5, 0, 0) == 0, "resync unchanged");

    check(ps_drop(&b, 1, 0, 0) == 0, "drop same slot unchanged");
    check(ps_drop(&b, 1, 0, 2) == 1, "same page swap changes");
    uint64_t expect1[5] = {3, 2, 1, 4, 5};
    for (int i = 0; i < 5; ++i)
        check(ps_at(&b, 0, i) == expect1[i], "swap order");
    check(ps_drop(&b, 5, 0, -1) == 0, "drop last to end unchanged");
    check(ps_drop(&b, 2, 0, -1) == 1, "move to end");
    uint64_t expect2[5] = {3, 1, 4, 5, 2};
    for (int i = 0; i < 5; ++i)
        check(ps_at(&b, 0, i) == expect2[i], "move end order");
    check(ps_drop(&b, 2, 0, 99) == 0, "empty slot when last unchanged");
    check(ps_drop(&b, 2, 0, 0) == 1, "swap to front");
    uint64_t expect3[5] = {2, 1, 4, 5, 3};
    for (int i = 0; i < 5; ++i)
        check(ps_at(&b, 0, i) == expect3[i], "swap front order");
    check(ps_drop(&b, 5, 0, 10) == 1, "empty slot moves to end");
    uint64_t expect4[5] = {2, 1, 4, 3, 5};
    for (int i = 0; i < 5; ++i)
        check(ps_at(&b, 0, i) == expect4[i], "empty slot end order");
    check(ps_drop(&b, 99, 0, 0) == 0, "missing id");
    check(ps_drop(&b, 2, -1, 0) == 0, "negative target page");
    check(ps_drop(&b, 2, 5, 0) == 0, "far target page");
}

static void test_cross_page(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem items[5] = {{1, 10, 1, 0}, {2, 20, 1, 0}, {3, 30, 1, 0},
                       {4, 40, 1, 0}, {5, 50, 1, 0}};
    ps_sync(&b, items, 5, 0, 0);

    check(ps_drop(&b, 1, 1, -1) == 1, "move to blank page 1");
    check(ps_pages(&b) == 3 && b.current == 0, "cross page keeps current");
    check(ps_count(&b, 0) == 4 && ps_count(&b, 1) == 1 && ps_at(&b, 1, 0) == 1,
          "page 1 content");
    check(ps_drop(&b, 2, 2, -1) == 1, "move to blank page 2");
    check(ps_pages(&b) == 4 && ps_count(&b, 2) == 1 && ps_at(&b, 2, 0) == 2,
          "page 2 content");

    b.current = 2;
    check(ps_drop(&b, 1, 2, -1) == 1, "empty middle page");
    check(ps_pages(&b) == 3, "middle page deleted");
    check(ps_count(&b, 1) == 2 && ps_at(&b, 1, 0) == 2 && ps_at(&b, 1, 1) == 1,
          "middle page renumber append");
    check(ps_count(&b, 2) == 0, "trailing blank page");
    check(b.current == 1, "current renumbered after middle delete");

    b.current = 2;
    check(ps_drop(&b, 2, 0, -1) == 1, "move item to page 0");
    check(ps_drop(&b, 1, 0, -1) == 1, "move last page item to page 0");
    check(ps_pages(&b) == 2 && b.current == 1, "last page emptied clamp current");
    check(ps_count(&b, 0) == 5, "all items page 0");

    PSBook c;
    memset(&c, 0, sizeof c);
    PSItem three[3] = {{10, 1, 0, 0}, {11, 1, 0, 0}, {12, 1, 0, 0}};
    ps_sync(&c, three, 3, 0, 0);
    ps_drop(&c, 10, 1, -1);
    ps_drop(&c, 11, 2, -1);
    check(ps_pages(&c) == 4 && ps_count(&c, 1) == 1 && ps_count(&c, 2) == 1,
          "three page setup");
    check(ps_drop(&c, 10, 2, -1) == 1, "source page 1 empties before target 2");
    check(ps_pages(&c) == 3 && ps_count(&c, 0) == 1 && ps_count(&c, 1) == 2,
          "target page shifted after delete");
    check(ps_at(&c, 1, 0) == 11 && ps_at(&c, 1, 1) == 10, "append after renumber");
}

static void test_reload(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem start[5] = {{1, 10, 1, 0}, {2, 10, 1, 0}, {3, 10, 2, 0},
                       {4, 20, 1, 0}, {5, 20, 2, 0}};
    ps_sync(&b, start, 5, 0, 0);
    ps_drop(&b, 3, 1, -1);
    ps_drop(&b, 4, 1, -1);
    check(ps_count(&b, 0) == 3 && ps_count(&b, 1) == 2, "reload setup");
    b.current = 1;

    PSItem fresh[7] = {
        {101, 10, 2, 0}, {102, 10, 1, 0}, {103, 10, 1, 0}, {5, 20, 2, 0},
        {104, 20, 1, 0}, {105, 30, 1, 0}, {106, 10, 1, 0}
    };
    check(ps_sync(&b, fresh, 7, 1, 1) == 1, "reload changes");
    check(b.count == 7 && ps_pages(&b) == 3, "reload count and pages");
    uint64_t p0[3] = {102, 103, 5};
    for (int i = 0; i < 3; ++i)
        check(ps_at(&b, 0, i) == p0[i], "reload page 0 one-to-one");
    uint64_t p1[4] = {101, 104, 105, 106};
    for (int i = 0; i < 4; ++i)
        check(ps_at(&b, 1, i) == p1[i], "reload page 1 append");
    check(b.entries[3].item.condition == 2 && b.entries[3].page == 1, "reload entry data");
    check(ps_sync(&b, fresh, 7, 1, 1) == 0, "reload repeat unchanged");

    PSBook c;
    memset(&c, 0, sizeof c);
    PSItem old2[2] = {{20, 5, 1, 0}, {21, 5, 1, 0}};
    ps_sync(&c, old2, 2, 0, 0);
    PSItem changed[2] = {{20, 5, 7, 0}, {99, 5, 7, 0}};
    check(ps_sync(&c, changed, 2, 0, 1) == 1, "reload pass 2 and 3 changes");
    check(c.count == 2 && c.entries[0].item.id == 20 && c.entries[0].item.condition == 7,
          "reload pass 2 type and id");
    check(c.entries[1].item.id == 99 && c.entries[1].item.condition == 7 &&
          c.entries[1].page == 0, "reload pass 3 type only");
}

static void test_sync_removal(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem old[4] = {{1, 1, 0, 0}, {2, 2, 0, 0}, {3, 3, 0, 0}, {4, 4, 0, 0}};
    ps_sync(&b, old, 4, 0, 0);
    ps_drop(&b, 3, 1, -1);
    ps_drop(&b, 4, 1, -1);
    check(ps_count(&b, 0) == 2 && ps_count(&b, 1) == 2, "removal setup");

    PSItem now[3] = {{3, 3, 0, 0}, {4, 4, 0, 0}, {5, 5, 0, 0}};
    check(ps_sync(&b, now, 3, 1, 0) == 1, "sync removal changes");
    check(b.count == 3 && ps_pages(&b) == 3, "sync removal pages");
    check(ps_count(&b, 0) == 2 && ps_at(&b, 0, 0) == 3 && ps_at(&b, 0, 1) == 4,
          "emptied page renumbered");
    check(ps_count(&b, 1) == 1 && ps_at(&b, 1, 0) == 5, "new item appended newPage");
    check(ps_sync(&b, now, 3, 1, 0) == 0, "sync repeat unchanged");

    PSItem shuffled[3] = {{5, 5, 0, 0}, {4, 4, 0, 0}, {3, 3, 0, 0}};
    check(ps_sync(&b, shuffled, 3, 0, 0) == 0, "existing order ignores input order");

    PSItem next[4] = {{5, 5, 0, 0}, {4, 4, 0, 0}, {3, 3, 0, 0}, {6, 6, 0, 0}};
    check(ps_sync(&b, next, 4, 99, 0) == 1, "new item append clamped");
    check(ps_count(&b, 2) == 1 && ps_at(&b, 2, 0) == 6 && ps_pages(&b) == 4,
          "append on clamped trailing page");

    check(ps_sync(&b, NULL, 0, 0, 0) == 1 && b.count == 0 && ps_pages(&b) == 1,
          "sync removes all items");
}

static void test_quest_pages(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem items[5] = {{1, 10, 1, 0}, {2, 10, 1, 0}, {3, 20, 2, 1},
                       {4, 20, 1, 0}, {5, 20, 1, 1}};
    check(ps_sync(&b, items, 5, 0, 0) == 1, "quest sync changes");
    check(b.quest_page == 3 && ps_pages(&b) == 4, "quest page index");
    check(ps_house_pages(&b) == 2 && ps_equipment_pages(&b) == 3,
          "house and equipment page counts");
    check(ps_count(&b, 0) == 3 && ps_count(&b, 1) == 0 && ps_count(&b, 2) == 2,
          "quest page content separated");
    check(ps_at(&b, 0, 0) == 1 && ps_at(&b, 0, 1) == 2 && ps_at(&b, 0, 2) == 4,
          "normal order preserved");
    check(ps_at(&b, 2, 0) == 3 && ps_at(&b, 2, 1) == 5, "quest order preserved");
    check(ps_drop(&b, 3, 0, -1) == 0, "quest item cannot leave locked page");
    check(ps_drop(&b, 1, 2, -1) == 0, "normal item cannot enter locked page");
    check(ps_drop(&b, 1, 1, -1) == 1, "normal item moves to blank page before quest");
    check(b.quest_page == 4 && ps_house_pages(&b) == 3 && ps_equipment_pages(&b) == 4,
          "quest page shifts after new normal page");
    check(ps_count(&b, 1) == 1 && ps_at(&b, 1, 0) == 1 &&
          ps_count(&b, 3) == 2 && ps_at(&b, 3, 0) == 3, "shifted quest content");
    check(ps_drop(&b, 1, 0, -1) == 1, "normal item moves back");
    check(b.quest_page == 3 && ps_house_pages(&b) == 2 && ps_equipment_pages(&b) == 3 &&
          ps_count(&b, 0) == 3 && ps_count(&b, 2) == 2, "quest page shifts back");
}

static void test_equipment_capacity(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem items[111];
    for (int i = 0; i < 106; ++i) items[i] = (PSItem){(uint64_t)(i + 1), 10, 1, 0};
    for (int i = 0; i < 5; ++i)
        items[106 + i] = (PSItem){(uint64_t)(107 + i), 20, 1, 1};
    check(ps_sync(&b, items, 111, 0, 0) == 1, "106 normal + 5 quest sync");
    check(b.count == 111 && b.quest_page == 3, "quest page after 106 normal items");
    check(ps_count(&b, 0) == 106 && ps_count(&b, 1) == 0 && ps_count(&b, 2) == 5,
          "quest items separated from normal page");
    check(ps_house_pages(&b) == 2 && ps_equipment_pages(&b) == 3,
          "house keeps 2 pages, equipment adds locked quest page");
    check(ps_drop(&b, 107, 0, -1) == 0, "equipment quest page cannot release item");
    check(ps_drop(&b, 1, 2, -1) == 0, "normal item cannot enter equipment quest page");
    check(ps_drop(&b, 1, 1, -1) == 1, "normal item moves to blank page before quest");
    check(b.quest_page == 4 && ps_house_pages(&b) == 3 && ps_equipment_pages(&b) == 4,
          "quest lock page shifts with new normal page");
    check(ps_drop(&b, 1, 0, -1) == 1 && b.quest_page == 3 &&
          ps_house_pages(&b) == 2 && ps_equipment_pages(&b) == 3,
          "quest lock page shifts back");
    check(ps_valid(&b), "capacity book valid");
}

static void test_retain_and_equip(void) {
    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem all[5] = {{1, 10, 1, 0}, {2, 10, 1, 0}, {3, 20, 2, 0},
                     {4, 20, 2, 0}, {5, 30, 1, 1}};
    ps_sync(&b, all, 5, 0, 0);
    PSItem equipped[4] = {{1, 10, 1, 0}, {3, 20, 2, 0}, {4, 20, 2, 0}, {5, 30, 1, 1}};
    PSBook before = b;
    check(ps_sync_view(&b, equipped, 4, 0, 0, 1) == 0, "retained equipped item unchanged");
    check(book_same(&b, &before), "equipped item keeps page ownership");
    PSItem filtered[4] = {{1, 10, 1, 0}, {2, 10, 1, 0}, {3, 20, 2, 0}, {4, 20, 2, 0}};
    check(ps_sync_view(&b, filtered, 4, 0, 0, 1) == 0, "retained quest item unchanged");
    check(book_same(&b, &before), "quest item keeps page ownership");
    PSItem with_new[5] = {{1, 10, 1, 0}, {2, 10, 1, 0}, {3, 20, 2, 0},
                          {4, 20, 2, 0}, {6, 40, 1, 0}};
    check(ps_sync_view(&b, with_new, 5, 0, 0, 1) == 1, "new item appended while retaining");
    check(ps_count(&b, 0) == 5 && ps_at(&b, 0, 0) == 1 && ps_at(&b, 0, 4) == 6,
          "retained order before new item");
    check(ps_count(&b, 2) == 1 && ps_at(&b, 2, 0) == 5 && b.quest_page == 3,
          "quest page retained");
    check(ps_remove_id(&b, 2) == 1 && b.count == 5 && ps_count(&b, 0) == 4 &&
          ps_at(&b, 0, 0) == 1 && ps_at(&b, 0, 1) == 3,
          "removed id compacts page");
}

static int make_test_path(wchar_t *out, const wchar_t *name) {
    DWORD n = GetModuleFileNameW(NULL, out, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    wchar_t *slash = wcsrchr(out, L'\\');
    if (!slash) return 0;
    slash[1] = 0;
    if (wcslen(out) + wcslen(name) >= MAX_PATH) return 0;
    wcscat(out, name);
    return 1;
}

static int write_legacy_file(const wchar_t *path) {
    PSFileHeaderLegacy header;
    header.magic = PS_FILE_MAGIC;
    header.version = PS_FILE_VERSION_LEGACY;
    header.count = 2;
    header.current = 0;
    header.enabled = 1;
    PSFileEntry entries[2] = {{11, 100, 1, 0}, {12, 100, 1, 0}};
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    BOOL ok = WriteFile(file, &header, sizeof header, &written, NULL) &&
              written == sizeof header;
    if (ok) {
        written = 0;
        ok = WriteFile(file, entries, sizeof entries, &written, NULL) &&
             written == sizeof entries;
    }
    CloseHandle(file);
    return ok ? 1 : 0;
}

static int patch_file(const wchar_t *path, DWORD offset, const void *data, DWORD len) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER pos;
    pos.QuadPart = offset;
    BOOL ok = SetFilePointerEx(file, pos, NULL, FILE_BEGIN);
    DWORD written = 0;
    if (ok) ok = WriteFile(file, data, len, &written, NULL) && written == len;
    CloseHandle(file);
    return ok ? 1 : 0;
}

static int truncate_file(const wchar_t *path, DWORD size) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER pos;
    pos.QuadPart = size;
    BOOL ok = SetFilePointerEx(file, pos, NULL, FILE_BEGIN) && SetEndOfFile(file);
    CloseHandle(file);
    return ok ? 1 : 0;
}

static void expect_bad_file(const wchar_t *path, PSBook *loaded, const PSBook *sentinel) {
    *loaded = *sentinel;
    check(ps_load(loaded, path) == -1, "invalid file returns -1");
    check(book_same(loaded, sentinel), "invalid file leaves book untouched");
}

static void test_persistence(void) {
    wchar_t path[MAX_PATH], tmp[MAX_PATH], missing[MAX_PATH];
    check(make_test_path(path, L"test_pages.roundtrip.bin"), "file path");
    check(make_test_path(tmp, L"test_pages.roundtrip.bin.tmp"), "temp path");
    check(make_test_path(missing, L"test_pages.missing.bin"), "missing path");
    DeleteFileW(path);
    DeleteFileW(tmp);
    DeleteFileW(missing);

    PSBook b;
    memset(&b, 0, sizeof b);
    PSItem items[4] = {{11, 1, 1, 0}, {12, 1, 1, 0}, {13, 2, 2, 0}, {14, 2, 2, 0}};
    ps_sync(&b, items, 4, 0, 0);
    ps_drop(&b, 13, 1, -1);
    ps_drop(&b, 14, 1, -1);
    b.enabled = 1;
    b.current = 1;

    check(ps_save(&b, path) == 1, "save succeeds");
    check(GetFileAttributesW(tmp) == INVALID_FILE_ATTRIBUTES, "temp file removed");
    PSBook loaded;
    memset(&loaded, 0x55, sizeof loaded);
    check(ps_load(&loaded, path) == 1, "load succeeds");
    check(book_same(&loaded, &b), "save load roundtrip");
    check(ps_pages(&loaded) == 3 && ps_count(&loaded, 0) == 2 &&
          ps_at(&loaded, 1, 1) == 14, "loaded content");

    PSBook quest;
    memset(&quest, 0, sizeof quest);
    PSItem qitems[3] = {{21, 1, 1, 0}, {22, 2, 2, 1}, {23, 3, 1, 1}};
    ps_sync(&quest, qitems, 3, 0, 0);
    quest.enabled = 1;
    check(ps_save(&quest, path) == 1, "save quest book");
    check(ps_load(&loaded, path) == 1 && book_same(&loaded, &quest), "quest book roundtrip");
    check(ps_house_pages(&loaded) == 2 && ps_equipment_pages(&loaded) == 3,
          "quest pages persisted");

    PSBook capacity;
    memset(&capacity, 0, sizeof capacity);
    PSItem capacity_items[111];
    for (int i = 0; i < 106; ++i)
        capacity_items[i] = (PSItem){(uint64_t)(i + 1), 10, 1, 0};
    for (int i = 0; i < 5; ++i)
        capacity_items[106 + i] = (PSItem){(uint64_t)(107 + i), 20, 1, 1};
    ps_sync(&capacity, capacity_items, 111, 0, 0);
    capacity.enabled = 1;
    capacity.current = 2;
    check(ps_save(&capacity, path) == 1, "save capacity quest book");
    check(ps_load(&loaded, path) == 1 && book_same(&loaded, &capacity),
          "capacity quest book roundtrip");
    check(loaded.count == 111 && loaded.quest_page == 3 &&
          ps_count(&loaded, 0) == 106 && ps_count(&loaded, 2) == 5,
          "capacity quest layout persisted");

    PSBook empty;
    memset(&empty, 0, sizeof empty);
    check(ps_save(&empty, path) == 1, "save empty book");
    check(ps_load(&loaded, path) == 1 && book_same(&loaded, &empty), "empty book roundtrip");

    check(ps_drop(&b, 11, 0, -1) == 1, "modify before overwrite");
    check(ps_save(&b, path) == 1, "save overwrite");
    check(ps_load(&loaded, path) == 1 && book_same(&loaded, &b), "overwrite roundtrip");

    loaded = b;
    check(ps_load(&loaded, missing) == 0, "missing file returns 0");
    check(loaded.count == 0 && loaded.current == 0 && loaded.quest_page == 0 &&
          ps_pages(&loaded) == 1, "missing file zeroes book");

    check(write_legacy_file(path) == 1, "write legacy file");
    check(ps_load(&loaded, path) == 1, "legacy v1 layout loads");
    check(loaded.quest_page == 0 && loaded.enabled == 1 && loaded.count == 2 &&
          ps_count(&loaded, 0) == 2 && ps_at(&loaded, 0, 0) == 11 &&
          ps_at(&loaded, 0, 1) == 12, "legacy layout content");
    PSItem legacy_live[3] = {{11, 100, 1, 0}, {12, 100, 1, 0}, {13, 200, 1, 1}};
    check(ps_sync_view(&loaded, legacy_live, 3, 0, 0, 1) == 1,
          "legacy layout gains quest page");
    check(loaded.quest_page == 3 && ps_house_pages(&loaded) == 2 &&
          ps_equipment_pages(&loaded) == 3 && ps_count(&loaded, 0) == 2 &&
          ps_count(&loaded, 2) == 1 && ps_at(&loaded, 2, 0) == 13,
          "legacy house pages unchanged");
    check(ps_save(&loaded, path) == 1, "save upgraded legacy layout");
    PSBook reloaded;
    memset(&reloaded, 0, sizeof reloaded);
    check(ps_load(&reloaded, path) == 1 && book_same(&reloaded, &loaded),
          "upgraded layout roundtrip");

    PSBook bad = b;
    bad.entries[1].page = 5;
    check(ps_save(&bad, path) == 0, "invalid book save rejected");
    check(ps_load(&loaded, path) == 1 && book_same(&loaded, &reloaded),
          "rejected save leaves previous file");

    PSBook sentinel;
    memset(&sentinel, 0, sizeof sentinel);
    PSItem s[2] = {{7, 7, 7, 0}, {8, 8, 8, 0}};
    ps_sync(&sentinel, s, 2, 0, 0);

    uint32_t badval = 0;
    check(ps_save(&b, path) == 1, "resave for corruption tests");
    check(patch_file(path, 0, &badval, 4), "patch magic");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave magic");
    badval = PS_FILE_VERSION + 1;
    check(patch_file(path, 4, &badval, 4), "patch version");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave version");
    badval = 9999;
    check(patch_file(path, 8, &badval, 4), "patch count");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave count");
    badval = 99;
    check(patch_file(path, 12, &badval, 4), "patch current");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave current");
    badval = 2;
    check(patch_file(path, 16, &badval, 4), "patch enabled");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave enabled");
    badval = 99;
    check(patch_file(path, 20, &badval, 4), "patch quest page");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave enabled");
    uint32_t badPage = 5;
    DWORD pageOffset = (DWORD)(sizeof(PSFileHeader) + sizeof(PSFileEntry) +
                               offsetof(PSFileEntry, page));
    check(patch_file(path, pageOffset, &badPage, 4), "patch page gap");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave page");
    check(truncate_file(path, 0), "truncate to empty");
    expect_bad_file(path, &loaded, &sentinel);

    check(ps_save(&b, path) == 1, "resave truncate");
    check(truncate_file(path, (DWORD)(sizeof(PSFileHeader) +
                                      sizeof(PSFileEntry) + 3)),
          "truncate mid entry");
    expect_bad_file(path, &loaded, &sentinel);

    DeleteFileW(path);
    DeleteFileW(tmp);
    DeleteFileW(missing);
}

int main(void) {
    test_basic();
    test_cross_page();
    test_reload();
    test_sync_removal();
    test_quest_pages();
    test_equipment_capacity();
    test_retain_and_equip();
    test_persistence();
    if (failures) {
        printf("%d test(s) failed\n", failures);
        return 1;
    }
    printf("all paged storage tests passed\n");
    return 0;
}

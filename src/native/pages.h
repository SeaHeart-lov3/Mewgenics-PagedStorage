/* Paged storage: self-contained paged item book, persistence and sync.
   No global objects; all functions are static inline. */
#ifndef PAGED_STORAGE_PAGES_H
#define PAGED_STORAGE_PAGES_H

#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

#define PS_MAX_ENTRIES 1024
#define PS_MIN_SIDE 6
#define PS_FILE_MAGIC 0x4B425350u /* "PSBK" */
#define PS_FILE_VERSION 2u
#define PS_FILE_VERSION_LEGACY 1u

typedef struct {
    uint64_t id, type;
    int condition;
    int quest;
} PSItem;

typedef struct {
    PSItem item;
    int page;
} PSEntry;

typedef struct {
    int count, current, enabled;
    /* 0 = no quest page; otherwise quest page index + 1. */
    int quest_page;
    PSEntry entries[1024];
} PSBook;

typedef struct {
    uint32_t magic, version;
    int32_t count, current, enabled;
    int32_t quest_page;
} PSFileHeader;

typedef struct {
    uint32_t magic, version;
    int32_t count, current, enabled;
} PSFileHeaderLegacy;

typedef struct {
    uint64_t id, type;
    int32_t condition, page;
} PSFileEntry;

static inline int ps_pages(const PSBook *book) {
    if (!book || book->count <= 0) return 1;
    int count = book->count > PS_MAX_ENTRIES ? PS_MAX_ENTRIES : book->count;
    int last = book->entries[count - 1].page;
    return last < 0 ? 1 : last + 2;
}

static inline int ps_quest_index(const PSBook *book) {
    return book && book->quest_page > 0 ? book->quest_page - 1 : -1;
}

/* Home keeps its original trailing blank page; equipment additionally shows
   the trailing locked quest page. */
static inline int ps_house_pages(const PSBook *book) {
    return book && book->quest_page > 0 ? book->quest_page - 1 : ps_pages(book);
}

static inline int ps_equipment_pages(const PSBook *book) {
    return book && book->quest_page > 0 ? book->quest_page : ps_pages(book);
}

static inline int ps_view_pages(const PSBook *book, int equipment) {
    return equipment ? ps_equipment_pages(book) : ps_house_pages(book);
}

static inline int ps_count(const PSBook *book, int page) {
    if (!book || page < 0 || book->count <= 0) return 0;
    int count = book->count > PS_MAX_ENTRIES ? PS_MAX_ENTRIES : book->count;
    int total = 0;
    for (int i = 0; i < count; ++i) {
        int p = book->entries[i].page;
        if (p == page) ++total;
        else if (p > page) break;
    }
    return total;
}

static inline int ps_side(int count) {
    if (count <= PS_MIN_SIDE * PS_MIN_SIDE) return PS_MIN_SIDE;
    int side = PS_MIN_SIDE;
    while ((int64_t)side * side < count) ++side;
    return side;
}

static inline uint64_t ps_at(const PSBook *book, int page, int index) {
    if (!book || page < 0 || index < 0 || book->count <= 0) return 0;
    int count = book->count > PS_MAX_ENTRIES ? PS_MAX_ENTRIES : book->count;
    int seen = 0;
    for (int i = 0; i < count; ++i) {
        int p = book->entries[i].page;
        if (p < page) continue;
        if (p > page) break;
        if (seen == index) return book->entries[i].item.id;
        ++seen;
    }
    return 0;
}

static inline void ps_remove_index(PSBook *book, int index) {
    int page = book->entries[index].page;
    for (int i = index; i + 1 < book->count; ++i)
        book->entries[i] = book->entries[i + 1];
    --book->count;
    int has = 0, higher = 0;
    for (int i = 0; i < book->count; ++i) {
        if (book->entries[i].page == page) has = 1;
        else if (book->entries[i].page > page) higher = 1;
    }
    if (!has && higher) {
        for (int i = 0; i < book->count; ++i)
            if (book->entries[i].page > page) --book->entries[i].page;
        if (book->quest_page > 0 && page < book->quest_page - 1) --book->quest_page;
        if (book->current > page) --book->current;
    }
    if (book->current < 0) book->current = 0;
    int pages = ps_pages(book);
    if (book->current >= pages) book->current = pages - 1;
}

static inline int ps_remove_id(PSBook *book, uint64_t id) {
    if (!book || !id || book->count <= 0) return 0;
    for (int i = 0; i < book->count; ++i) {
        if (book->entries[i].item.id != id) continue;
        int page = book->entries[i].page;
        int was_quest = page == ps_quest_index(book);
        ps_remove_index(book, i);
        if (was_quest && book->quest_page > 0) {
            int has = 0;
            int q = ps_quest_index(book);
            for (int j = 0; j < book->count; ++j)
                if (book->entries[j].page == q) has = 1;
            if (!has) book->quest_page = 0;
        }
        return 1;
    }
    return 0;
}

/* Keep exactly one blank normal page before a quest page. */
static inline void ps_normalize_quest(PSBook *book) {
    if (!book || book->quest_page <= 0) return;
    int q = book->quest_page - 1;
    int normal = 0;
    while (normal < book->count && book->entries[normal].page < q) ++normal;
    if (normal == book->count) { book->quest_page = 0; return; }
    int last = normal > 0 ? book->entries[normal - 1].page : -1;
    int wanted = last + 2;
    if (wanted != q) {
        int delta = wanted - q;
        for (int i = normal; i < book->count; ++i) book->entries[i].page += delta;
        book->quest_page = wanted + 1;
    }
}

static inline int ps_drop(PSBook *book, uint64_t id, int targetPage, int targetIndex) {
    if (!book || id == 0 || book->count <= 0 || book->count > PS_MAX_ENTRIES) return 0;
    int q = ps_quest_index(book);
    int maxPage = q >= 0 ? q : ps_pages(book);
    if (targetPage < 0 || targetPage >= maxPage) return 0;
    int from = -1;
    for (int i = 0; i < book->count; ++i) {
        if (book->entries[i].item.id == id) { from = i; break; }
    }
    if (from < 0) return 0;
    int sourcePage = book->entries[from].page;
    if (q >= 0 && sourcePage == q) return 0;
    if (q >= 0 && sourcePage > q) return 0;
    if (targetPage == sourcePage) {
        int first = 0;
        while (first < book->count && book->entries[first].page < sourcePage) ++first;
        int last = first;
        while (last < book->count && book->entries[last].page == sourcePage) ++last;
        int count = last - first;
        int pos = from - first;
        if (targetIndex == pos) return 0;
        if (targetIndex < 0 || targetIndex >= count) {
            if (pos == count - 1) return 0;
            PSEntry moving = book->entries[from];
            for (int i = from; i + 1 < last; ++i) book->entries[i] = book->entries[i + 1];
            book->entries[last - 1] = moving;
            return 1;
        }
        PSEntry tmp = book->entries[from];
        book->entries[from] = book->entries[first + targetIndex];
        book->entries[first + targetIndex] = tmp;
        return 1;
    }
    PSEntry moving = book->entries[from];
    int becomesEmpty = 1;
    for (int i = 0; i < book->count; ++i) {
        if (i != from && book->entries[i].page == sourcePage) { becomesEmpty = 0; break; }
    }
    ps_remove_index(book, from);
    int dest = targetPage;
    if (becomesEmpty && sourcePage < dest) --dest;
    int q2 = ps_quest_index(book);
    int limit = q2 >= 0 ? q2 : ps_pages(book);
    if (dest < 0) dest = 0;
    if (dest >= limit) dest = limit - 1;
    int insert = 0;
    while (insert < book->count && book->entries[insert].page <= dest) ++insert;
    for (int i = book->count; i > insert; --i) book->entries[i] = book->entries[i - 1];
    moving.page = dest;
    book->entries[insert] = moving;
    ++book->count;
    ps_normalize_quest(book);
    return 1;
}

static inline int ps_item_equal(const PSItem *a, const PSItem *b) {
    return a->id == b->id && a->type == b->type &&
           a->condition == b->condition && a->quest == b->quest;
}

static inline int ps_entry_equal(const PSEntry *a, const PSEntry *b) {
    return a->page == b->page && ps_item_equal(&a->item, &b->item);
}

static inline int ps_book_equal(const PSBook *a, const PSBook *b) {
    if (a->count != b->count || a->current != b->current ||
        a->enabled != b->enabled || a->quest_page != b->quest_page) return 0;
    for (int i = 0; i < a->count; ++i)
        if (!ps_entry_equal(&a->entries[i], &b->entries[i])) return 0;
    return 1;
}

/* retain_missing keeps entries for items that are equipped or hidden by a
   native view filter; their page ownership returns when the item reappears. */
static inline int ps_sync_view(PSBook *book, const PSItem *items, int n,
                               int newPage, int reload, int retain_missing) {
    if (!book || book->count < 0 || book->count > PS_MAX_ENTRIES) return 0;
    if (n < 0 || n > PS_MAX_ENTRIES || (n > 0 && !items)) return 0;

    PSBook before = *book;
    int oldCount = before.count;
    int map[PS_MAX_ENTRIES];
    unsigned char usedItem[PS_MAX_ENTRIES];
    memset(usedItem, 0, sizeof usedItem);
    for (int i = 0; i < oldCount; ++i) map[i] = -1;

    if (!reload) {
        for (int i = 0; i < oldCount; ++i) {
            uint64_t id = before.entries[i].item.id;
            if (!id) continue;
            for (int j = 0; j < n; ++j) {
                if (usedItem[j]) continue;
                if (items[j].id == id) {
                    map[i] = j;
                    usedItem[j] = 1;
                    break;
                }
            }
        }
    } else {
        for (int pass = 0; pass < 4; ++pass) {
            for (int i = 0; i < oldCount; ++i) {
                if (map[i] >= 0) continue;
                const PSItem *oldItem = &before.entries[i].item;
                for (int j = 0; j < n; ++j) {
                    if (usedItem[j]) continue;
                    const PSItem *newItem = &items[j];
                    if (oldItem->type != newItem->type) continue;
                    if (pass < 2 && oldItem->condition != newItem->condition) continue;
                    if ((pass == 0 || pass == 2) && oldItem->id != newItem->id) continue;
                    map[i] = j;
                    usedItem[j] = 1;
                    break;
                }
            }
        }
    }

    PSBook result;
    memset(&result, 0, sizeof result);
    result.current = before.current;
    result.enabled = before.enabled;
    PSEntry quest[PS_MAX_ENTRIES];
    int questCount = 0;
    int oldQ = ps_quest_index(&before);
    int lastPage = -1;
    int pageIndex = -1;
    for (int i = 0; i < oldCount; ++i) {
        int wasQuest = oldQ >= 0 && before.entries[i].page == oldQ;
        int matched = map[i] >= 0;
        if (!matched && !retain_missing) continue;
        PSItem item = matched ? items[map[i]] : before.entries[i].item;
        int isQuest = matched ? item.quest != 0 : wasQuest;
        if (matched && wasQuest != isQuest) {
            usedItem[map[i]] = 0;
            continue;
        }
        item.quest = isQuest ? 1 : 0;
        if (isQuest) {
            if (questCount >= PS_MAX_ENTRIES) return 0;
            quest[questCount].item = item;
            quest[questCount].page = 0;
            ++questCount;
            continue;
        }
        if (result.count >= PS_MAX_ENTRIES) return 0;
        int oldPage = before.entries[i].page;
        if (oldQ >= 0 && oldPage >= oldQ) oldPage = 0;
        if (oldPage != lastPage) {
            lastPage = oldPage;
            ++pageIndex;
        }
        PSEntry *e = &result.entries[result.count++];
        e->item = item;
        e->page = pageIndex;
    }

    int normalPages = result.count > 0 ? result.entries[result.count - 1].page + 2 : 1;
    int dest = newPage < 0 ? 0 : newPage;
    if (dest >= normalPages) dest = normalPages - 1;
    int insert = result.count;
    for (int i = 0; i < result.count; ++i) {
        if (result.entries[i].page > dest) { insert = i; break; }
    }
    for (int j = 0; j < n; ++j) {
        if (usedItem[j]) continue;
        if (items[j].quest) {
            if (questCount >= PS_MAX_ENTRIES) return 0;
            quest[questCount].item = items[j];
            quest[questCount].item.quest = 1;
            quest[questCount].page = 0;
            ++questCount;
            continue;
        }
        if (result.count >= PS_MAX_ENTRIES) return 0;
        for (int k = result.count; k > insert; --k)
            result.entries[k] = result.entries[k - 1];
        result.entries[insert].item = items[j];
        result.entries[insert].item.quest = 0;
        result.entries[insert].page = dest;
        ++insert;
        ++result.count;
    }

    if (questCount > 0) {
        if (result.count + questCount > PS_MAX_ENTRIES) return 0;
        int lastNormal = result.count > 0 ? result.entries[result.count - 1].page : -1;
        int q = lastNormal + 2;
        for (int i = 0; i < questCount; ++i) {
            quest[i].item.quest = 1;
            quest[i].page = q;
            result.entries[result.count++] = quest[i];
        }
        result.quest_page = q + 1;
    } else {
        result.quest_page = 0;
    }

    if (result.current < 0) result.current = 0;
    int pages = ps_pages(&result);
    if (result.current >= pages) result.current = pages - 1;

    if (ps_book_equal(&before, &result)) return 0;
    *book = result;
    return 1;
}

static inline int ps_sync(PSBook *book, const PSItem *items, int n, int newPage, int reload) {
    return ps_sync_view(book, items, n, newPage, reload, 0);
}

static inline int ps_valid(const PSBook *book) {
    if (!book) return 0;
    if (book->count < 0 || book->count > PS_MAX_ENTRIES) return 0;
    if (book->enabled != 0 && book->enabled != 1) return 0;
    if (book->quest_page < 0) return 0;
    int q = ps_quest_index(book);
    if (book->quest_page > 0 && q < 1) return 0;
    int prev = -1;
    int normalLast = -1;
    int questCount = 0;
    for (int i = 0; i < book->count; ++i) {
        const PSEntry *e = &book->entries[i];
        if (!e->item.id || !e->item.type || e->page < 0) return 0;
        if (q >= 0 && e->page > q) return 0;
        if (i && e->page < prev) return 0;
        if (q >= 0 && e->page == q) {
            ++questCount;
        } else {
            if (normalLast < 0) {
                if (e->page != 0) return 0;
            } else if (e->page != normalLast && e->page != normalLast + 1) {
                return 0;
            }
            normalLast = e->page;
        }
        prev = e->page;
    }
    if (q >= 0) {
        if (!questCount) return 0;
        if (normalLast != q - 2) return 0;
    }
    if (book->current < 0 || book->current >= ps_pages(book)) return 0;
    return 1;
}

static inline int ps_save(const PSBook *book, const wchar_t *path) {
    if (!book || !path || !path[0] || !ps_valid(book)) return 0;
    PSFileHeader header;
    header.magic = PS_FILE_MAGIC;
    header.version = PS_FILE_VERSION;
    header.count = book->count;
    header.current = book->current;
    header.enabled = book->enabled;
    header.quest_page = book->quest_page;
    PSFileEntry entries[PS_MAX_ENTRIES];
    for (int i = 0; i < book->count; ++i) {
        entries[i].id = book->entries[i].item.id;
        entries[i].type = book->entries[i].item.type;
        entries[i].condition = book->entries[i].item.condition;
        entries[i].page = book->entries[i].page;
    }
    size_t len = wcslen(path);
    if (len + 5 > 1024) return 0;
    wchar_t tmp[1024];
    memcpy(tmp, path, (len + 1) * sizeof(wchar_t));
    tmp[len] = L'.';
    tmp[len + 1] = L't';
    tmp[len + 2] = L'm';
    tmp[len + 3] = L'p';
    tmp[len + 4] = 0;
    HANDLE file = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    DWORD headerBytes = (DWORD)sizeof(PSFileHeader);
    BOOL ok = WriteFile(file, &header, headerBytes, &written, NULL) && written == headerBytes;
    if (ok && book->count > 0) {
        DWORD entryBytes = (DWORD)((size_t)book->count * sizeof(PSFileEntry));
        written = 0;
        ok = WriteFile(file, entries, entryBytes, &written, NULL) && written == entryBytes;
    }
    if (ok) ok = FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(tmp);
        return 0;
    }
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return 0;
    }
    return 1;
}

static inline int ps_load(PSBook *book, const wchar_t *path) {
    if (!book || !path || !path[0]) return -1;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            memset(book, 0, sizeof *book);
            return 0;
        }
        return -1;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < (LONGLONG)sizeof(PSFileHeaderLegacy)) {
        CloseHandle(file);
        return -1;
    }
    PSFileHeaderLegacy legacy;
    DWORD got = 0;
    DWORD legacyBytes = (DWORD)sizeof(PSFileHeaderLegacy);
    if (!ReadFile(file, &legacy, legacyBytes, &got, NULL) || got != legacyBytes) {
        CloseHandle(file);
        return -1;
    }
    if (legacy.magic != PS_FILE_MAGIC ||
        (legacy.version != PS_FILE_VERSION_LEGACY && legacy.version != PS_FILE_VERSION)) {
        CloseHandle(file);
        return -1;
    }
    int32_t quest_page = 0;
    DWORD headerBytes = legacyBytes;
    if (legacy.version == PS_FILE_VERSION) {
        DWORD extra = 0;
        headerBytes = (DWORD)sizeof(PSFileHeader);
        if (!ReadFile(file, &quest_page, sizeof(quest_page), &extra, NULL) ||
            extra != sizeof(quest_page)) {
            CloseHandle(file);
            return -1;
        }
    }
    if (legacy.count < 0 || legacy.count > PS_MAX_ENTRIES ||
        legacy.current < 0 || (legacy.enabled != 0 && legacy.enabled != 1) ||
        quest_page < 0) {
        CloseHandle(file);
        return -1;
    }
    uint64_t expected = (uint64_t)headerBytes +
                        (uint64_t)(uint32_t)legacy.count * sizeof(PSFileEntry);
    if ((uint64_t)size.QuadPart != expected) {
        CloseHandle(file);
        return -1;
    }
    PSFileEntry entries[PS_MAX_ENTRIES];
    if (legacy.count > 0) {
        DWORD entryBytes = (DWORD)((size_t)legacy.count * sizeof(PSFileEntry));
        got = 0;
        if (!ReadFile(file, entries, entryBytes, &got, NULL) || got != entryBytes) {
            CloseHandle(file);
            return -1;
        }
    }
    CloseHandle(file);
    PSBook tmp;
    memset(&tmp, 0, sizeof tmp);
    tmp.count = legacy.count;
    tmp.current = legacy.current;
    tmp.enabled = legacy.enabled;
    tmp.quest_page = legacy.version == PS_FILE_VERSION ? quest_page : 0;
    int q = ps_quest_index(&tmp);
    for (int i = 0; i < tmp.count; ++i) {
        const PSFileEntry *fe = &entries[i];
        if (!fe->id || !fe->type || fe->page < 0) return -1;
        tmp.entries[i].item.id = fe->id;
        tmp.entries[i].item.type = fe->type;
        tmp.entries[i].item.condition = fe->condition;
        tmp.entries[i].item.quest = (q >= 0 && fe->page == q) ? 1 : 0;
        tmp.entries[i].page = fe->page;
    }
    if (!ps_valid(&tmp)) return -1;
    *book = tmp;
    return 1;
}

#endif

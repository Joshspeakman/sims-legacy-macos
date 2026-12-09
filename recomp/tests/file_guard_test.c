/* Moving and deleting change only the data folder: MoveFileExA refuses a game file like MoveFileA, and
 * SetFileInformationByHandle (std::filesystem's remove and resize_file) really deletes and truncates, in the data folder
 * only. Runs on a stand-in game folder in a temporary directory. The link fixture (guest memory, stubs) is the thread
 * lifecycle test's. */
#define main thread_lifecycle_main
#include "thread_lifecycle_test.c"
#undef main
#include <sys/stat.h>
extern char w32_drive_c[1024], w32_game_overlay[1024], w32_game_layer[1024], w32_game_dir[1024];
void imp_kernel32_MoveFileExA(Ctx *), imp_kernel32_SetFileInformationByHandle(Ctx *), imp_kernel32_CreateFileA(Ctx *),
     imp_kernel32_WriteFile(Ctx *), imp_kernel32_CloseHandle(Ctx *), imp_kernel32_GetLastError(Ctx *), imp_kernel32_CreateDirectoryA(Ctx *);
static uint32_t str_at;
static uint32_t gstr(const char *s) { static uint32_t off; uint32_t a = str_at + off; strcpy((char *)G_MEM + a, s); off += (uint32_t)strlen(s) + 1; return a; }
static uint32_t call(Ctx *c, void (*f)(Ctx *), int n, const uint32_t *a)
{
    c->esp = sp; memset(G_MEM + sp, 0, 64); for (int k = 0; k < n; k++) rt_w32(G_MEM, sp + 4 + 4 * k, a[k]);
    f(c); return c->eax;
}
#define CALL(c, f, ...) call(c, f, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4), (uint32_t[]){__VA_ARGS__})
static uint32_t err(Ctx *c) { return CALL(c, imp_kernel32_GetLastError, 0); }
static void put(const char *p, const char *s) { FILE *f = fopen(p, "wb"); assert(f); fputs(s, f); assert(!fclose(f)); }
static int exists(const char *p) { struct stat st; return !stat(p, &st); }
static long size_of(const char *p) { struct stat st; assert(!stat(p, &st)); return (long)st.st_size; }
static char *at(const char *dir, const char *name) { static char b[4][2048]; static int i; i = (i + 1) % 4; snprintf(b[i], 2048, "%s/%s", dir, name); return b[i]; }
static uint32_t open_file(Ctx *c, const char *win, uint32_t access, uint32_t disp, uint32_t flags)
{
    return CALL(c, imp_kernel32_CreateFileA, gstr(win), access, 7, 0, disp, flags, 0);
}
static uint32_t set_info(Ctx *c, uint32_t h, uint32_t cls, uint64_t v, uint32_t size)
{
    uint32_t buf = str_at + 60000; rt_w32(G_MEM, buf, (uint32_t)v); rt_w32(G_MEM, buf + 4, (uint32_t)(v >> 32));
    return CALL(c, imp_kernel32_SetFileInformationByHandle, h, cls, buf, size);
}
int main(void)
{
    G_MEM = mmap(0, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); assert(G_MEM != MAP_FAILED);
    w32_process_heap = heap_create(0, 0); sp = vm_alloc(0, 1 << 20, 0x3000, 4); str_at = vm_alloc(0, 1 << 16, 0x3000, 4);
    Ctx c = {.fs_base = w32_new_thread_teb(sp, sp + (1 << 20))};
    char root[] = "/tmp/native-file-guard-XXXXXX"; assert(mkdtemp(root));
    /* the installed layout: the overlay <data>/game, the game copied into <data>/game-files (one name the other's prefix) */
    snprintf(w32_game_dir, 1024, "%s/game-files", root); snprintf(w32_game_overlay, 1024, "%s/game", root);
    snprintf(w32_game_layer, 1024, "%s/layer", root); snprintf(w32_drive_c, 1024, "%s/drive_c", root);
    assert(!mkdir(w32_game_dir, 0700) && !mkdir(w32_game_overlay, 0700) && !mkdir(w32_game_layer, 0700) && !mkdir(w32_drive_c, 0700));
    put(at(w32_game_dir, "base.txt"), "base"); put(at(w32_game_layer, "layer.txt"), "layer");

    /* MoveFileExA: a game file or an expansion layer file stays where it is */
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("base.txt"), gstr("moved.txt"), 0) == 0 && err(&c) == 5);
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("base.txt"), gstr("moved.txt"), 1) == 0 && err(&c) == 5);
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("layer.txt"), gstr("moved.txt"), 1) == 0 && err(&c) == 5);
    assert(exists(at(w32_game_dir, "base.txt")) && exists(at(w32_game_layer, "layer.txt")) && !exists(at(w32_game_overlay, "moved.txt")));
    /* ... in the data folder it moves, replacing a file only when asked */
    put(at(w32_drive_c, "a.txt"), "first"); put(at(w32_drive_c, "b.txt"), "other");
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("C:\\a.txt"), gstr("C:\\b.txt"), 0) == 0 && err(&c) == 183);
    assert(exists(at(w32_drive_c, "a.txt")) && size_of(at(w32_drive_c, "b.txt")) == 5);
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("C:\\a.txt"), gstr("C:\\b.txt"), 1) == 1);
    assert(!exists(at(w32_drive_c, "a.txt")) && exists(at(w32_drive_c, "b.txt")));
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("C:\\b.txt"), gstr("C:\\c.txt"), 0) == 1 && exists(at(w32_drive_c, "c.txt")));
    put(at(w32_game_overlay, "saved.txt"), "saved");                       /* a file the game wrote over its own folder */
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("saved.txt"), gstr("saved2.txt"), 0) == 1 && exists(at(w32_game_overlay, "saved2.txt")));
    assert(CALL(&c, imp_kernel32_MoveFileExA, gstr("C:\\c.txt"), 0, 4) == 0 && err(&c) == 87 && exists(at(w32_drive_c, "c.txt")));

    /* SetFileInformationByHandle: resize_file truncates, remove deletes (both classes), in the data folder */
    uint32_t h = open_file(&c, "C:\\data.bin", 0xc0000000u, 2, 0x80); assert(h != 0xffffffffu);
    uint32_t buf = gstr("0123456789"), wr = str_at + 60100;
    assert(CALL(&c, imp_kernel32_WriteFile, h, buf, 10, wr, 0) == 1 && size_of(at(w32_drive_c, "data.bin")) == 10);
    assert(set_info(&c, h, 6, 3, 8) == 1 && size_of(at(w32_drive_c, "data.bin")) == 3);
    assert(set_info(&c, h, 6, 3, 4) == 0 && err(&c) == 24);
    assert(set_info(&c, h, 0, 0, 40) == 1);                                 /* FileBasicInfo: accepted, nothing changes */
    assert(set_info(&c, h, 21, 0, 4) == 1 && exists(at(w32_drive_c, "data.bin")));   /* no delete flag */
    assert(set_info(&c, h, 21, 1 | 2, 4) == 1 && !exists(at(w32_drive_c, "data.bin")));
    assert(CALL(&c, imp_kernel32_CloseHandle, h) == 1);
    put(at(w32_drive_c, "old.txt"), "old");
    h = open_file(&c, "C:\\old.txt", 0x00010000u, 3, 0x80); assert(h != 0xffffffffu);
    assert(set_info(&c, h, 4, 0, 1) == 1 && exists(at(w32_drive_c, "old.txt")));
    assert(set_info(&c, h, 4, 1, 1) == 1 && !exists(at(w32_drive_c, "old.txt")));
    assert(CALL(&c, imp_kernel32_CloseHandle, h) == 1);
    /* a game file: neither deleted nor truncated */
    h = open_file(&c, "base.txt", 0x80010000u, 3, 0x80); assert(h != 0xffffffffu);
    assert(set_info(&c, h, 21, 1, 4) == 0 && err(&c) == 5);
    assert(set_info(&c, h, 4, 1, 1) == 0 && err(&c) == 5);
    assert(set_info(&c, h, 6, 0, 8) == 0 && err(&c) == 5);
    assert(CALL(&c, imp_kernel32_CloseHandle, h) == 1);
    assert(exists(at(w32_game_dir, "base.txt")) && size_of(at(w32_game_dir, "base.txt")) == 4);
    /* a folder: removed once empty, as on Windows */
    assert(CALL(&c, imp_kernel32_CreateDirectoryA, gstr("C:\\dir"), 0) == 1); put(at(w32_drive_c, "dir/in.txt"), "x");
    h = open_file(&c, "C:\\dir", 0x00010000u, 3, 0x02000000); assert(h != 0xffffffffu);
    assert(set_info(&c, h, 21, 1, 4) == 0 && err(&c) == 145 && exists(at(w32_drive_c, "dir/in.txt")));
    assert(!unlink(at(w32_drive_c, "dir/in.txt")));
    assert(set_info(&c, h, 21, 1, 4) == 1 && !exists(at(w32_drive_c, "dir")));
    assert(CALL(&c, imp_kernel32_CloseHandle, h) == 1);
    /* a class not handled fails instead of reporting success; a bad handle fails */
    h = open_file(&c, "C:\\c.txt", 0x80000000u, 3, 0x80); assert(h != 0xffffffffu);
    assert(set_info(&c, h, 3, 0, 8) == 0 && err(&c) == 87 && exists(at(w32_drive_c, "c.txt")));
    assert(CALL(&c, imp_kernel32_CloseHandle, h) == 1);
    assert(set_info(&c, 0xbad0, 4, 1, 1) == 0 && err(&c) == 6);

    const char *left[] = {"drive_c/c.txt", "game/saved2.txt", "game-files/base.txt", "layer/layer.txt"};
    for (int k = 0; k < 4; k++) assert(!unlink(at(root, left[k])));
    assert(!rmdir(w32_game_dir) && !rmdir(w32_game_overlay) && !rmdir(w32_game_layer) && !rmdir(w32_drive_c) && !rmdir(root));
    puts("file_guard: MoveFileExA and SetFileInformationByHandle change the data folder only; delete, truncate and moves work there");
}

#include "kernel/vga_shell.h"

static int in_screensaver = 0;
static unsigned long idle_counter = 0;
#define IDLE_THRESHOLD 100000000  

static void screensaver_init(void);

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;

// VGA framebuffer
volatile unsigned short * const VGA_FB = (volatile unsigned short *)0xB8000;
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
static const u8 DEFAULT_ATTR = 0x0F; 
static unsigned short cursor_pos = 0;

extern void out(u16 port, u8 value);

static void out_port(u16 port, u8 val) {
    out(port, val);
}
static void vga_scroll(void);
// ===== VGA =====
void vga_set_cursor_pos(unsigned short pos) {
    cursor_pos = pos;
    out_port(0x3D4, 14);
    out_port(0x3D5, (u8)((pos >> 8) & 0xFF));
    out_port(0x3D4, 15);
    out_port(0x3D5, (u8)(pos & 0xFF));
}

unsigned short vga_get_cursor_pos() {
    return cursor_pos;
}

static void write_cell_at(unsigned short idx, char ch, u8 attr) {
    VGA_FB[idx] = ((unsigned short)attr << 8) | (unsigned char)ch;
}

void vga_clear() {
    unsigned short cell = ((unsigned short)DEFAULT_ATTR << 8) | (unsigned char)' ';
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; ++i)
        VGA_FB[i] = cell;
    cursor_pos = 0;
    vga_set_cursor_pos(cursor_pos);
}

void vga_putc(char c) {
    if (c == '\n') {
        unsigned short row = cursor_pos / VGA_WIDTH;
        cursor_pos = (row + 1) * VGA_WIDTH;
    } else if (c == '\r') {
        unsigned short row = cursor_pos / VGA_WIDTH;
        cursor_pos = row * VGA_WIDTH;
    } else {
        write_cell_at(cursor_pos++, c, DEFAULT_ATTR);
    }

    if (cursor_pos >= VGA_WIDTH * VGA_HEIGHT) {
        vga_scroll();
    }

    vga_set_cursor_pos(cursor_pos);
}

void vga_puts(const char *s) {
    while (*s)
        vga_putc(*s++);
}

void vga_shell_init() {
    vga_clear();
    vga_puts("Simple VGA Shell Ready.\n");
    vga_puts("> ");
}

void init_kernel(void) {

    vga_clear();
    vga_puts("Kernel initialized.\n");
}

_Noreturn void halt_loop(void) {

    while (1) {
        asm volatile("hlt");
    }
}

static inline unsigned char inb(unsigned short port) {
    unsigned char result;
    asm volatile("inb %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

static int keyboard_has_data() {
    return inb(0x64) & 1;
}

static const char keymap[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t', 'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0,'\\','z',
    'x','c','v','b','n','m',',','.','/', 0,'*', 0,' ', 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

#define LINE_MAX 128
static char linebuf[LINE_MAX];
static int linepos = 0;

static void vga_set_cursor(unsigned short pos) {
    cursor_pos = pos;
    out(0x3D4, 14);
    out(0x3D5, (pos >> 8) & 0xFF);
    out(0x3D4, 15);
    out(0x3D5, pos & 0xFF);
}

void vga_backspace() {
    if (cursor_pos > 0) {
        cursor_pos--;
        VGA_FB[cursor_pos] = ((unsigned short)DEFAULT_ATTR << 8) | ' ';
        vga_set_cursor(cursor_pos);
    }
}

void vga_newline() {
    unsigned short row = cursor_pos / VGA_WIDTH;
    cursor_pos = (row + 1) * VGA_WIDTH;
    if (cursor_pos >= VGA_WIDTH * VGA_HEIGHT) {

        vga_scroll();
    } else {
        vga_set_cursor_pos(cursor_pos);
    }
}

static void vga_scroll(void) {
    unsigned int total = VGA_WIDTH * VGA_HEIGHT;
    unsigned int last_row_start = (VGA_HEIGHT - 1) * VGA_WIDTH;

    for (int i = 0; i < last_row_start; ++i) {
        VGA_FB[i] = VGA_FB[i + VGA_WIDTH];
    }

    unsigned short blank = ((unsigned short)DEFAULT_ATTR << 8) | (unsigned char)' ';
    for (unsigned int i = last_row_start; i < total; ++i) {
        VGA_FB[i] = blank;
    }

    cursor_pos = last_row_start;
    vga_set_cursor_pos(cursor_pos);
}

#define LINE_MAX 128
static char linebuf[LINE_MAX];

static void shell_prompt() {
    vga_puts("> ");
}

static int kstrcmp(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return (*a < *b) ? -1 : 1;
        a++; b++;
    }
    if (*a == *b) return 0;
    return (*a < *b) ? -1 : 1;
}

#define MAX_FILES 10
#define MAX_FILENAME 32
#define MAX_FILE_CONTENT 2000

typedef struct {
    char name[MAX_FILENAME];
    char content[MAX_FILE_CONTENT];
    int used;
} File;

static File files[MAX_FILES];
static int in_files_mode = 0;
static void files_list() {
    int found = 0;
    for (int i = 0; i < MAX_FILES; i++) {
        if (files[i].used) {
            vga_puts(files[i].name);
            vga_newline();
            found = 1;
        }
    }
    if (!found) {
        vga_puts("(no files)");
        vga_newline();
    }
}

static void files_create(const char *name) {

    if (name[0] == '\0') {
        vga_puts("Usage: create <name>");
        vga_newline();
        return;
    }

    for (int i = 0; i < MAX_FILES; i++) {
        if (files[i].used && kstrcmp(files[i].name, name) == 0) {
            vga_puts("File already exists.");
            vga_newline();
            return;
        }
    }

    for (int i = 0; i < MAX_FILES; i++) {
        if (!files[i].used) {
            files[i].used = 1;
            int j = 0;
            while (name[j] && j < MAX_FILENAME - 1) {
                files[i].name[j] = name[j];
                j++;
            }
            files[i].name[j] = '\0';
            files[i].content[0] = '\0';
            vga_puts("File created: ");
            vga_puts(files[i].name);
            vga_newline();
            return;
        }
    }

    vga_puts("Error: no free file slots!");
    vga_newline();
}

static void files_delete(const char *name) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (files[i].used && kstrcmp(files[i].name, name) == 0) {
            files[i].used = 0;
            files[i].name[0] = '\0';
            files[i].content[0] = '\0';
            vga_puts("Deleted file: ");
            vga_puts(name);
            vga_newline();
            return;
        }
    }
    vga_puts("No such file.");
    vga_newline();
}

static void shell_run_command(const char *cmd) {
    if (cmd[0] == '\0') {
        vga_newline();
        return;
    }

    char command[64];
    char arg[128];
    int i = 0, j = 0;
    while (cmd[i] && cmd[i] != ' ' && i < 63) {
        command[i] = cmd[i];
        i++;
    }
    command[i] = '\0';
    if (cmd[i] == ' ') {
        i++;
        while (cmd[i] && j < 127) {
            arg[j++] = cmd[i++];
        }
    }
    arg[j] = '\0';

    // --- files ---
    if (in_files_mode) {
        if (kstrcmp(command, "exit") == 0) {
            in_files_mode = 0;
            vga_puts("Exiting files mode.");
            vga_newline();
        } else if (kstrcmp(command, "list") == 0) {
            files_list();
        } else if (kstrcmp(command, "create") == 0) {
            files_create(arg);
        } else if (kstrcmp(command, "delete") == 0) {
            files_delete(arg);
        } else if (kstrcmp(command, "edit") == 0) {
            for (int i = 0; i < MAX_FILES; i++) {
                if (files[i].used && kstrcmp(files[i].name, arg) == 0) {
                    vga_puts("Editing file: ");
                    vga_puts(files[i].name);
                    vga_newline();
                    vga_puts("Current content:\n");
                    vga_puts(files[i].content);
                    vga_newline();
                    vga_puts("(Type text, then ';wq' on new line to save and exit)\n");
                    vga_newline();

                    char buffer[MAX_FILE_CONTENT];
                    int pos = 0;
                    buffer[0] = '\0';

                    while (1) {
                        if (!keyboard_has_data()) continue;
                        unsigned char scancode = inb(0x60);
                        if (scancode & 0x80) continue;

                        char c = keymap[scancode];
                        if (!c) continue;

                        if (c == '\r' || c == '\n') {
                            vga_newline();
                         
                            if (pos >= 3 && buffer[pos-3] == ';' && buffer[pos-2] == 'w' && buffer[pos-1] == 'q') {
                                buffer[pos-3] = '\0'; 
                                break;
                            }

                            if (pos < MAX_FILE_CONTENT - 1)
                                buffer[pos++] = '\n';
                        }
                        else if (c == '\b') {
                            if (pos > 0) {
                                pos--;
                                vga_backspace();
                            }
                        }
                        else {
                            if (pos < MAX_FILE_CONTENT - 1) {
                                buffer[pos++] = c;
                                vga_putc(c);
                            }
                        }
                    }

                    buffer[pos] = '\0';
                    for (int j = 0; j < MAX_FILE_CONTENT; j++)
                        files[i].content[j] = buffer[j];

                    vga_newline();
                    vga_puts("File saved!");
                    vga_newline();
                    return;
                }
            }

            vga_puts("No such file to edit.");
            vga_newline();
        }
        else {
            vga_puts("Unknown files command. Use: list, create, delete, edit, exit");
            vga_newline();
        }
        return;
    }

    if (kstrcmp(command, "help") == 0) {
        vga_newline();
        vga_puts("Available commands:");
        vga_newline();
        vga_puts("  help   - show this message");
        vga_newline();
        vga_puts("  clear  - clear screen");
        vga_newline();
        vga_puts("  files  - enter file manager");
        vga_newline();
        vga_puts("  screensaver  - DVD icon");
        vga_newline();
    } else if (kstrcmp(command, "clear") == 0) {
        vga_clear();
    } else if (kstrcmp(command, "files") == 0) {
        in_files_mode = 1;
        vga_puts("Entering files mode...");
        vga_newline();
        vga_puts("Available: list, create <name>, delete <name>, edit <name>, exit");
        vga_newline();     
    } else if (kstrcmp(command, "screensaver") == 0) {
    vga_puts("Starting screensaver. Press any key to exit.\n");
    in_screensaver = 1;

    screensaver_init(); 

    in_screensaver = 0;
    vga_clear();
    shell_prompt();
}

    else {
        vga_newline();
        vga_puts("Unknown command: ");
        vga_puts(cmd);
        vga_newline();
    }
}

static void shell_submit_line() {
    linebuf[linepos] = '\0';
    shell_run_command(linebuf);
    linepos = 0;
    shell_prompt();
}

void shell_handle_key(char ch) {
    if (ch == '\b') {
        if (linepos > 0) {
            linepos--;
            vga_backspace();
        }
    } else if (ch == '\r' || ch == '\n') {
        vga_newline();
        shell_submit_line();
    } else {
        if (linepos < LINE_MAX - 1) {
            linebuf[linepos++] = ch;
            vga_putc(ch);
        }
    }
}

void shell_init() {
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; ++i)
        VGA_FB[i] = ((unsigned short)DEFAULT_ATTR << 8) | ' ';
    cursor_pos = 0;
    vga_set_cursor(cursor_pos);
    shell_prompt();
}

void kernel_entry(void) {
    init_kernel();
    vga_clear();
    vga_puts("Simple OS Shell (type 'help' for info)\n");
    shell_prompt();  //">"

    while (1) {
        if (!keyboard_has_data()) {
            idle_counter++;

            if (idle_counter > IDLE_THRESHOLD) {
                vga_puts("\nIdle timeout reached. Starting screensaver...\n");
                in_screensaver = 1;
                screensaver_init(); 
                in_screensaver = 0;
                idle_counter = 0; 
                vga_clear();
                shell_prompt();
            }

            continue;
        }

        idle_counter = 0;

        unsigned char scancode = inb(0x60);
        if (scancode & 0x80)
            continue;

        char c = keymap[scancode];
        if (!c)
            continue;

        if (c == '\b') {
            if (linepos > 0) {
                linepos--;
                vga_backspace();
                linebuf[linepos] = '\0';
            }
        }
        else if (c == '\n' || c == '\r') {
            vga_newline();
            linebuf[linepos] = '\0';
            shell_run_command(linebuf);
            linepos = 0;
            shell_prompt();
        }
        else {
            if (linepos < LINE_MAX - 1) {
                linebuf[linepos++] = c;
                linebuf[linepos] = '\0';
                vga_putc(c);
            }
        }
    }

}

typedef struct {
    int x, y;       
    int dx, dy;     
    char symbol;    
    u8 color;       
} DVDLogo;

// --- Screensaver ---
static void screensaver_init(void);

static void delay(unsigned int cycles) {
    for (volatile unsigned int i = 0; i < cycles; ++i);
}

static void clear_screen(void) {
    for (int y = 0; y < 25; y++) {
        for (int x = 0; x < 80; x++) {
            VGA_FB[y * 80 + x] = (0x0F << 8) | ' ';
        }
    }
}
static void clear_keyboard_buffer(void) {
    for (int i = 0; i < 256; i++) {
        if (keyboard_has_data()) {
            inb(0x60); 
        } else {
            delay(10000);
        }
    }
}

static void screensaver_init(void) {
    clear_screen();
    clear_keyboard_buffer();

    int x = 0, y = 0;
    int dx = 1, dy = 1;

    // ASCII
    const char *logo[] = {
    "   /\\_/\\  ",
    "  ( o.o ) ",
    "   > ^ <  "
    };
    int logo_height = 3;
    int logo_width = 9;
    u8 color = 0x0E; // жовтий

    while (1) {
        if (keyboard_has_data()) {
            unsigned char sc = inb(0x60);
            if (!(sc & 0x80)) break;
        }

        x += dx;
        y += dy;

        if (x <= 0) { x = 0; dx = 1; }
        else if (x + logo_width >= VGA_WIDTH) { x = VGA_WIDTH - logo_width; dx = -1; }

        if (y <= 0) { y = 0; dy = 1; }
        else if (y + logo_height >= VGA_HEIGHT) { y = VGA_HEIGHT - logo_height; dy = -1; }

        clear_screen();

        for (int row = 0; row < logo_height; row++) {
            for (int col = 0; col < logo_width; col++) {
                char c = logo[row][col];
                if (c != ' ') {
                    int pos_x = x + col;
                    int pos_y = y + row;
                    if (pos_x >= 0 && pos_x < VGA_WIDTH && pos_y >= 0 && pos_y < VGA_HEIGHT)
                        VGA_FB[pos_y * VGA_WIDTH + pos_x] = (color << 8) | c;
                }
            }
        }

        delay(15000000); 
    }

    clear_screen();
    vga_puts("Exiting screensaver...\n");
    shell_prompt();
}



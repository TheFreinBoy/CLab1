// vga_shell.h
#ifndef VGA_SHELL_H
#define VGA_SHELL_H

#include <stddef.h>
typedef unsigned short u16;
typedef unsigned int u32;

void vga_init();
void vga_clear();
void vga_putc(char c);
void vga_puts(const char *s);
void vga_backspace();
void vga_newline();
void vga_set_cursor_pos(unsigned short pos);
unsigned short vga_get_cursor_pos();

void shell_init();
void shell_handle_key(char ch);

#endif
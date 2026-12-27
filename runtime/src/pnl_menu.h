// The in-game menu (pnl_menu.c). SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { PNL_IN_UP, PNL_IN_DOWN, PNL_IN_LEFT, PNL_IN_RIGHT, PNL_IN_OK, PNL_IN_BACK };
enum { PNL_MENU_NONE, PNL_MENU_QUIT };

void pnl_menu_init(int w, int h, const char *title);   // loads the font; the menu stays off without one
void pnl_menu_resize(int w, int h);
int pnl_menu_is_open(void);
void pnl_menu_open(void);
void pnl_menu_close(void);
void pnl_menu_toggle(void);
void pnl_menu_redraw(void);
int pnl_menu_input(int what);       // a menu press; PNL_MENU_QUIT = leave the game
void pnl_menu_tick(uint64_t now_ms); // the frame rate counter

// The bottom screen's stats page (pnl_stats.c): touch buttons for what the menu does, from any thread
enum { PNL_QUICK_SHOT, PNL_QUICK_POWER, PNL_QUICK_CAP, PNL_QUICK_CHEATS, PNL_QUICK_N };
int pnl_menu_quick_label(int q, char *out, size_t n);   // 0: the game has none of it
void pnl_menu_quick(int q);
int pnl_menu_cheats(void);                              // how many rows the cheat list has
int pnl_menu_cheat(int i, char *name, size_t n, int *on);   // its kind (0 a cheat, 1 always on, 2 cannot run, 3 a heading), -1: none
void pnl_menu_cheat_flip(int i);
int pnl_menu_shot_busy(void);   // a screenshot is being written
void pnl_journal_tick(uint64_t now_ms, int menu_open); void pnl_journal_menu(uint64_t now_ms); void pnl_journal_end(uint64_t now_ms);   // pnl_journal.c
void pnl_vitals(int *batt, int *charging, float *temp);   // pnl_stats.c: the battery's level (-1: none) and the hottest CPU / GPU zone (0: none)

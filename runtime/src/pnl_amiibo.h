// Peanuts Native for Linux: the amiibo stand from the in-game menu (pnl_amiibo.c)
#pragma once
#include <stddef.h>
#define PNL_AMIIBO_MAX 256
typedef struct { char key[64], id[17], uid[15], dir[600], title[160], nick[64]; long long added_ms; } pnl_amiibo;
int pnl_amiibo_enabled(void);                     // the game was started with amiibo on
int pnl_amiibo_list(const pnl_amiibo **out);      // the player's own amiibo, by name
int pnl_amiibo_place(int i);                       // 1 found at once, 2 found when the game looks, 0 refused
void pnl_amiibo_remove(void);
int pnl_amiibo_status(int *searching, char *on, size_t cap);   // the stand's state; on: the name of the amiibo on the stand

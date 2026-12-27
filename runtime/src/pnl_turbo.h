// pnl_turbo.c: buttons that press by themselves
#pragma once
#include <stdint.h>
void pnl_turbo_parse(const char *spec);
int pnl_turbo_has(int key);
void pnl_turbo_key(int dev, int key, int down, uint64_t now_ms);   // in place of nxhost_input_key for a pad's buttons
int pnl_turbo_tick(uint64_t now_ms);
void pnl_turbo_release(void);
void pnl_turbo_gone(int dev);

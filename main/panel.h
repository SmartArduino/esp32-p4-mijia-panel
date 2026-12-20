#pragma once
#include "catalog.h"
#include "spec.h"

typedef enum { LOGIN, LOGOUT, SYNC, OPEN, READ, WRITE, RUN, DEMO } command_t;

// The LVGL task owns this state. A worker publishes changes under board_lock.
typedef struct {
    catalog_t cat;
    spec_t detail;
    int device;   // -1 when no detail is open
    bool busy, demo, authorized, remembered;
    char message[160];
    char qr[1024];
} panel_t;

void ui_start(panel_t *view);
void ui_refresh(void);
void panel_submit(command_t cmd, int index, double value);
void panel_cancel_login(void);

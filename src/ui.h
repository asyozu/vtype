#ifndef VTYPE_TRAY_H
#define VTYPE_TRAY_H

#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>

void tray_init(HINSTANCE hInst, bool enabled);
void tray_update(bool enabled);
void tray_cleanup(void);

#endif
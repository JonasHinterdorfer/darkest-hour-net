/* Shared declarations for dhnet.dll. */
#pragma once
#include <windows.h>
#include <dplay.h>

#define DHNET_VERSION "0.1.0"

void logf_(const char *fmt, ...);
void guid_str(const GUID *g, char *out);
void hexdump(const char *tag, const void *data, DWORD size);
const char *ansi_or_null(const char *s);
void log_session(const char *tag, const DPSESSIONDESC2 *sd);

/* net.c */
HRESULT net_get_class_object(REFCLSID rclsid, REFIID riid, void **out);
void net_shutdown(void);

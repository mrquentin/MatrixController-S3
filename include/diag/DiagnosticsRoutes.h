#pragma once

#ifndef _DIAGNOSTICSROUTES_h
#define _DIAGNOSTICSROUTES_h

#include <ESPAsyncWebServer.h>

/// /api/system/log, /api/system/resets and, with both as plain text, /api/system/report.
void addDiagnosticsRoutes(AsyncWebServer& server);

#endif

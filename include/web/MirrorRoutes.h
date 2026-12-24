#pragma once

#ifndef _MIRRORROUTES_h
#define _MIRRORROUTES_h

#include <ESPAsyncWebServer.h>
#include "display/FrameMirror.h"

/// GET /api/system/panel: what the panel shows now, as one binary FrameMirror::Frame, or 503 when
/// there is none to give. Read-only; the web UI asks for it a few times a second while its live view is open.
void addMirrorRoutes(AsyncWebServer& server, FrameMirror& mirror);

#endif

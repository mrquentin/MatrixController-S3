#pragma once

#ifndef _APPSTOREROUTES_h
#define _APPSTOREROUTES_h

#include <ESPAsyncWebServer.h>
#include "apps/AppCatalog.h"
#include "apps/AppManager.h"
#include "ota/FirmwareUpdate.h"

/// /api/apps/catalog and below: which apps there are to install, installing, updating and removing them, and
/// the repositories they come from. Every change takes the update password in the X-Update-Password header:
/// apps are code that the board runs, if in a sandbox.
void addAppStoreRoutes(AsyncWebServer& server, AppManager& apps, AppCatalog& catalog, const FirmwareUpdate& update);

#endif

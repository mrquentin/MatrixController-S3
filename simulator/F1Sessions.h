#pragma once
#include "net/HttpJson.h"

/// Answers the F1 app's GraphQL request with the sample session or the recording being played.
/// flag and pitClosed are the sample race controls. Returns the HTTP status.
int f1Response(const String& request, int flag, bool pitClosed, JsonDocument& doc, const JsonDocument* filter);

/// Makes an app fetch its data again, because the sample data changed.
void refreshApp(const char* id);

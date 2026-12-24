#pragma once

#ifndef _ORIGIN_h
#define _ORIGIN_h

#include <string_view>

/// True if a browser's Origin header ("http://matrixcontroller.local") names the same host and port as
/// the request's Host header ("matrixcontroller.local"), so the page asking came from this very address.
/// Anything else is foreign, including "null" (sandboxed pages, local files) and what can't be read.
///
/// The scheme only decides which port goes without saying: Host doesn't tell it, and behind an HTTPS
/// proxy the page is https while the board sees http. No Arduino dependencies, so it's unit tested.
bool isSameOrigin(std::string_view origin, std::string_view host);

/// True if a request comes from another site's page and could change something. origin is nullptr
/// without an Origin header: browsers always send one with these, curl and scripts have none to name.
bool isForeignChange(bool readOnly, const char* origin, std::string_view host);

#endif

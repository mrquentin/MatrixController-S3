#pragma once

#ifndef _MATRIX_HOST_h
#define _MATRIX_HOST_h

#include <cstddef>
#include <cstdint>

/// What the controller offers to apps, as WebAssembly imports. The other side is src/apps/WasmHost.cpp:
/// change both together, and MatrixApiMajor or MatrixApiMinor with them.
/// Colours are 0xRRGGBB, text and data are a pointer and a length.
#define MATRIX_IMPORT(name) __attribute__((import_module("matrix"), import_name(#name)))

extern "C" {
    MATRIX_IMPORT(log) void hostLog(const char* text, size_t length);
    /// Hands over what an export returns, for app_describe and app_configure
    MATRIX_IMPORT(result) void hostResult(const char* data, size_t length);

    MATRIX_IMPORT(fill) void hostFill(uint32_t color);
    MATRIX_IMPORT(set_pixel) void hostSetPixel(int32_t x, int32_t y, uint32_t color);
    MATRIX_IMPORT(fill_rect) void hostFillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
    MATRIX_IMPORT(draw_line) void hostDrawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
    MATRIX_IMPORT(draw_circle) void hostDrawCircle(int32_t cx, int32_t cy, int32_t radius, uint32_t color);
    MATRIX_IMPORT(fill_circle) void hostFillCircle(int32_t cx, int32_t cy, int32_t radius, uint32_t color);
    MATRIX_IMPORT(draw_text) void hostDrawText(int32_t x, int32_t y, const char* text, size_t length, uint32_t color, int32_t scale);
    MATRIX_IMPORT(width) int32_t hostWidth();
    MATRIX_IMPORT(height) int32_t hostHeight();

    MATRIX_IMPORT(millis) uint32_t hostMillis();
    MATRIX_IMPORT(epoch_ms) int64_t hostEpochMs();
    /// fields: second, minute, hour, day of the month, month from 0, years since 1900, weekday from
    /// Sunday, day of the year from 0, summer time
    MATRIX_IMPORT(local_time) void hostLocalTime(int64_t epochSeconds, int32_t* fields);
    MATRIX_IMPORT(to_epoch) int64_t hostToEpoch(const int32_t* fields);

    /// request: {"url", "body" as text for a POST, "filter", "timeout" in ms}. Returns its number, which
    /// app_http_done gets
    MATRIX_IMPORT(http_request) int32_t hostHttpRequest(const char* request, size_t length);

    /// The answer, only during app_http_done. Values have numbers: 1 is the whole answer, 0 is null
    MATRIX_IMPORT(json_field) int32_t hostJsonField(int32_t node, const char* key, size_t length);
    MATRIX_IMPORT(json_element) int32_t hostJsonElement(int32_t node, int32_t index);
    /// The first value in an array or object, and the one after another found this way. 0 at the end
    MATRIX_IMPORT(json_first) int32_t hostJsonFirst(int32_t node);
    MATRIX_IMPORT(json_next) int32_t hostJsonNext(int32_t node);
    /// These copy up to size bytes and return the whole length, -1 if it isn't text or wasn't found by
    /// going through an object
    MATRIX_IMPORT(json_text) int32_t hostJsonText(int32_t node, char* text, size_t size);
    MATRIX_IMPORT(json_key) int32_t hostJsonKey(int32_t node, char* text, size_t size);
    MATRIX_IMPORT(json_integer) int64_t hostJsonInteger(int32_t node, int64_t fallback);
    MATRIX_IMPORT(json_number) double hostJsonNumber(int32_t node, double fallback);
    MATRIX_IMPORT(json_boolean) int32_t hostJsonBoolean(int32_t node, int32_t fallback);
    /// Whether it's this text, or with part = 1, whether it has this text in it
    MATRIX_IMPORT(json_compare) int32_t hostJsonCompare(int32_t node, const char* text, size_t length, int32_t part);
}

#endif

#pragma once

#ifndef _MATRIX_JSON_h
#define _MATRIX_JSON_h

#include <cstddef>
#include <cstdint>
#include <string>

#ifndef __EMSCRIPTEN__
#include <ArduinoJson.h>
#endif

/// A value in the answer to a web request. The answer stays with the controller, which has it parsed
/// already: only what is asked for here is copied into the app, so large answers cost it nothing.
///
/// Fields that aren't there are null, and so is everything in them: data["a"]["b"] never fails. Only valid
/// until the callback that got it returns. To keep something, copy it: std::string name = data["name"].text();
class Json {
public:
    /// Null
    Json() = default;
    [[nodiscard]] bool isNull() const;
    explicit operator bool() const { return !isNull(); }

    /// A field of an object, or an element of an array
    Json operator[](const char* key) const;
    Json operator[](size_t index) const;

    /// These return fallback for null and for values of another kind.
    [[nodiscard]] std::string text(const char* fallback = "") const;
    /// Also takes numbers that are sent as text, e.g. "12"
    [[nodiscard]] int64_t integer(int64_t fallback = 0) const;
    [[nodiscard]] float number(float fallback = 0) const;
    [[nodiscard]] bool boolean(bool fallback = false) const;

    /// Without copying the text, so faster than text() when there's a lot to look through. False for
    /// anything but text.
    [[nodiscard]] bool equals(const char* text) const;
    [[nodiscard]] bool contains(const char* part) const;

    /// Goes through an array or an object: for (const Json item : data["list"]). key() is the name of a
    /// field found that way.
    class Iterator;
    [[nodiscard]] Iterator begin() const;
    [[nodiscard]] Iterator end() const;
    [[nodiscard]] std::string key() const;

#ifdef __EMSCRIPTEN__
    /// For the SDK. The controller's number for the value, 0 for null
    explicit Json(const int32_t node) : _node(node) {}

private:
    int32_t _node = 0;
#else
    /// For unit tests of apps on a computer
    Json(const JsonVariantConst value) : _value(value) {}

private:
    JsonVariantConst _value;
    std::string _key;
    size_t _index = 0;
    JsonVariantConst _parent;
    void fetch();
#endif
};

class Json::Iterator {
public:
    explicit Iterator(const Json& item) : _item(item) {}
    const Json& operator*() const { return _item; }
    Iterator& operator++();
    bool operator!=(const Iterator&) const;

private:
    Json _item;
};

#endif

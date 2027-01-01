// Json.h for unit tests on a computer: straight on top of ArduinoJson. In apps, it's in guest/Json.cpp
#ifndef __EMSCRIPTEN__

#include "matrix/Json.h"

#include <cstdlib>
#include <cstring>

bool Json::isNull() const { return _value.isNull(); }
Json Json::operator[](const char* key) const { return _value[key]; }
Json Json::operator[](const size_t index) const { return _value[index]; }

std::string Json::text(const char* fallback) const { return _value | fallback; }
int64_t Json::integer(const int64_t fallback) const {
    if (_value.is<int64_t>()) return _value.as<int64_t>();
    const char* text = _value.as<const char*>();
    if (!text) return fallback;
    char* end = nullptr;
    const long long parsed = strtoll(text, &end, 10);
    return end != text ? parsed : fallback;
}
float Json::number(const float fallback) const { return _value | fallback; }
bool Json::boolean(const bool fallback) const { return _value | fallback; }
bool Json::equals(const char* text) const { return _value.is<const char*>() && strcmp(_value.as<const char*>(), text) == 0; }
bool Json::contains(const char* part) const { return _value.is<const char*>() && strstr(_value.as<const char*>(), part); }

void Json::fetch() {
    size_t index = 0;
    _value = {};
    for (const JsonVariantConst item : _parent.as<JsonArrayConst>()) {
        if (index++ == _index) _value = item;
    }
    for (const JsonPairConst field : _parent.as<JsonObjectConst>()) {
        if (index++ != _index) continue;
        _value = field.value();
        _key = field.key().c_str();
    }
}
std::string Json::key() const { return _key; }
Json::Iterator Json::begin() const {
    Json item{JsonVariantConst()};
    item._parent = _value;
    item.fetch();
    return Iterator(item);
}
Json::Iterator Json::end() const {
    Json item{JsonVariantConst()};
    item._parent = _value;
    item._index = _value.size();
    return Iterator(item);
}
Json::Iterator& Json::Iterator::operator++() {
    ++_item._index;
    _item.fetch();
    return *this;
}
bool Json::Iterator::operator!=(const Iterator& other) const { return _item._index != other._item._index; }

#endif

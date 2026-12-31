#include "matrix/Json.h"

#include <cstring>
#include "Host.h"

bool Json::isNull() const { return _node == 0; }
Json Json::operator[](const char* key) const { return Json(_node ? hostJsonField(_node, key, strlen(key)) : 0); }
Json Json::operator[](const size_t index) const { return Json(_node ? hostJsonElement(_node, index) : 0); }

std::string Json::text(const char* fallback) const {
    const int32_t length = hostJsonText(_node, nullptr, 0);
    if (length < 0) return fallback;
    std::string text(length, '\0');
    hostJsonText(_node, text.data(), length);
    return text;
}
std::string Json::key() const {
    const int32_t length = hostJsonKey(_node, nullptr, 0);
    std::string key(length > 0 ? length : 0, '\0');
    if (length > 0) hostJsonKey(_node, key.data(), length);
    return key;
}
int64_t Json::integer(const int64_t fallback) const { return hostJsonInteger(_node, fallback); }
float Json::number(const float fallback) const { return static_cast<float>(hostJsonNumber(_node, fallback)); }
bool Json::boolean(const bool fallback) const { return hostJsonBoolean(_node, fallback); }
bool Json::equals(const char* text) const { return hostJsonCompare(_node, text, strlen(text), 0); }
bool Json::contains(const char* part) const { return hostJsonCompare(_node, part, strlen(part), 1); }

Json::Iterator Json::begin() const { return Iterator(Json(hostJsonFirst(_node))); }
Json::Iterator Json::end() const { return Iterator(Json(0)); }
Json::Iterator& Json::Iterator::operator++() {
    _item = Json(hostJsonNext(_item._node));
    return *this;
}
bool Json::Iterator::operator!=(const Iterator& other) const { return _item._node != other._item._node; }

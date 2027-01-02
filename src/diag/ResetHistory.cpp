#include "diag/ResetHistory.h"

#include <cinttypes>
#include <cstdio>
#include <ctime>

namespace {
    std::string describeTime(const uint32_t epoch) {
        const time_t seconds = epoch;
        tm utc{};
#ifdef _WIN32
        gmtime_s(&utc, &seconds);
#else
        gmtime_r(&seconds, &utc);
#endif
        char text[32];
        strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S UTC", &utc);
        return text;
    }

    void addNumber(std::string& out, const JsonObjectConst entry, const char* key, const char* label, const char* unit) {
        if (entry[key].isNull()) return;
        char line[64];
        snprintf(line, sizeof(line), "  %s: %" PRIu32 " %s\n", label, entry[key].as<uint32_t>(), unit);
        out += line;
    }

    void addText(std::string& out, const JsonObjectConst entry, const char* key, const char* label) {
        const char* text = entry[key] | "";
        if (!*text) return;
        out += std::string("  ") + label + ": " + text + "\n";
    }
}

namespace ResetHistory {
    void add(JsonDocument& history, const JsonObjectConst entry) {
        JsonDocument next(history.allocator());
        const JsonArray list = next.to<JsonArray>();
        list.add(entry);
        size_t logs = entry["log"].isNull() ? 0 : 1;
        for (const JsonObjectConst old : history.as<JsonArrayConst>()) {
            if (list.size() >= MaxEntries) break;
            JsonObject kept = list.add<JsonObject>();
            kept.set(old);
            if (!kept["log"].isNull() && ++logs > MaxLogs) kept.remove("log");
        }
        history = std::move(next);
    }

    std::string describe(const JsonArrayConst history) {
        std::string out;
        for (const JsonObjectConst entry : history) {
            out += std::string("* ") + (entry["reason"] | "UNKNOWN") + (entry["fault"] | false ? " (fault)" : "") + "\n";
            if (const uint32_t time = entry["time"] | 0u) out += "  last seen: " + describeTime(time) + "\n";
            addNumber(out, entry, "ranSeconds", "had run for", "s");
            addText(out, entry, "version", "firmware");
            addText(out, entry, "app", "app on the panel");
            addText(out, entry, "note", "note");
            addNumber(out, entry, "heapFree", "free heap", "bytes");
            addNumber(out, entry, "heapLowest", "lowest free heap", "bytes");
            addNumber(out, entry, "heapLargest", "largest block", "bytes");
            addNumber(out, entry, "psramFree", "free PSRAM", "bytes");
            if (const JsonObjectConst crash = entry["crash"]; !crash.isNull()) {
                addText(out, crash, "what", "crash");
                addText(out, crash, "task", "task");
                addText(out, crash, "otherTask", "task on the other core");
                addNumber(out, crash, "core", "core", "");
                out += "  backtrace:";
                for (const JsonVariantConst address : crash["backtrace"].as<JsonArrayConst>()) out += std::string(" ") + (address | "");
                out += "\n";
            }
            if (const char* log = entry["log"] | static_cast<const char*>(nullptr)) {
                out += "  log before it:\n";
                std::string line;
                for (const char* p = log; *p; ++p) {
                    line += *p;
                    if (*p != '\n' && p[1]) continue;
                    out += "    " + line;
                    line.clear();
                }
                if (out.back() != '\n') out += "\n";
            }
        }
        return out;
    }
}

#include "apps/WasmApp.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <new>
#include <utility>
#include <Arduino.h>
#include <wasm_export.h>
#include "Log.h"
#include "SystemClock.h"
#include "apps/CrashGuard.h"
#include "apps/PsramJson.h"
#include "display/DisplayConfig.h"
#include "display/Shapes.h"
#include "display/Text.h"

// The other side of sdk/src/guest/Host.h: what apps can call. Everything they pass is checked here, also
// for how long it could take, as nothing can interrupt the firmware's own code.

namespace {
    // Emscripten's stack is in the app's memory. This one is for the runtime's own frames
    constexpr uint32_t StackSize = 16 * 1024;
    constexpr const char* NotEnoughMemory = "Not enough memory";
    constexpr size_t MaxResult = 16 * 1024;
    constexpr size_t MaxValues = 8000;

    // How much a call may do. Counted in WebAssembly instructions, so the same everywhere. Far more than
    // the apps need: drawing takes them up to 30 thousand, an F1 answer with 500 messages 150 thousand
    constexpr int DrawInstructions = 500'000;
    constexpr int WorkInstructions = 1'500'000;
    /// Also for calls that spend their time in the firmware, which doesn't count as instructions
    constexpr uint32_t MaxCallMs = 500;

    // Far enough off the panel for anything that is drawn partly
    constexpr int32_t MaxCoordinate = 4096;
    constexpr int32_t MaxRadius = 512;
    constexpr int32_t MaxScale = 64;
    constexpr uint32_t MaxText = 1024;
    /// Of what is looked for in an answer
    constexpr uint32_t MaxKey = 128;

    constexpr const char* ExportNames[] = {"app_input", "app_configure", "app_activate", "app_deactivate",
                                           "app_step", "app_refresh", "app_http_done", "app_render"};

    bool inRange(const std::initializer_list<int32_t> coordinates) {
        return std::all_of(coordinates.begin(), coordinates.end(),
                           [](const int32_t value) { return value > -MaxCoordinate && value < MaxCoordinate; });
    }
}

/// The functions offered. Each gets its arguments in 64-bit cells, and leaves its result in the first.
struct WasmHost {
    static WasmApp& app(const wasm_exec_env_t environment) {
        return *static_cast<WasmApp*>(wasm_runtime_get_user_data(environment));
    }
    static void stop(const wasm_exec_env_t environment, const char* reason) {
        wasm_runtime_set_exception(wasm_runtime_get_module_inst(environment), reason);
    }
    static int32_t number(const uint64_t cell) { return static_cast<int32_t>(static_cast<uint32_t>(cell)); }

    /// Whether the app may go on with this call. Everything that takes the firmware a while asks this, as it
    /// doesn't count as instructions.
    static bool inTime(const wasm_exec_env_t environment) {
        if (millis() - app(environment)._calledMs <= MaxCallMs) return true;
        stop(environment, "took too long");
        return false;
    }

    /// A stretch of the app's memory, or nullptr if it isn't all in there, which also stops the app.
    template <typename T>
    static T* memory(const wasm_exec_env_t environment, const uint64_t address, const uint64_t size) {
        const wasm_module_inst_t instance = wasm_runtime_get_module_inst(environment);
        const auto start = static_cast<uint32_t>(address);
        if (!inTime(environment)) return nullptr;
        if (start % alignof(T) != 0) {
            stop(environment, "misaligned address");
            return nullptr;
        }
        // Sets the exception itself
        if (!wasm_runtime_validate_app_addr(instance, start, static_cast<uint32_t>(size))) return nullptr;
        return static_cast<T*>(wasm_runtime_addr_app_to_native(instance, start));
    }

    /// The display, or nullptr outside of app_render. Also ends calls that draw for too long.
    static IDisplay* display(const wasm_exec_env_t environment) {
        return inTime(environment) ? app(environment)._display : nullptr;
    }
    static Color color(const uint64_t cell) { return Color::fromHex(static_cast<uint32_t>(cell)); }

    static void log(wasm_exec_env_t environment, uint64_t* a) {
        const auto length = static_cast<uint32_t>(a[1]);
        if (const char* text = memory<const char>(environment, a[0], length)) {
            LOGF("%s: %.*s\n", app(environment)._id.c_str(), static_cast<int>(std::min<uint32_t>(length, 200)), text);
        }
    }
    static void result(wasm_exec_env_t environment, uint64_t* a) {
        const auto length = static_cast<uint32_t>(a[1]);
        if (length > MaxResult) return stop(environment, "result too large");
        const char* data = memory<const char>(environment, a[0], length);
        if (!data) return;
        try {
            app(environment)._result.assign(data, length);
        } catch (const std::bad_alloc&) {
            stop(environment, "not enough memory");
        }
    }

    static void fill(wasm_exec_env_t environment, uint64_t* a) {
        if (IDisplay* panel = display(environment)) panel->fill(color(a[0]));
    }
    static void setPixel(wasm_exec_env_t environment, uint64_t* a) {
        IDisplay* panel = display(environment);
        const int32_t x = number(a[0]), y = number(a[1]);
        if (panel && x >= 0 && y >= 0 && x < panel->width() && y < panel->height()) {
            panel->setPixel(static_cast<int16_t>(x), static_cast<int16_t>(y), color(a[2]));
        }
    }
    static void fillRect(wasm_exec_env_t environment, uint64_t* a) {
        IDisplay* panel = display(environment);
        const auto narrow = [](const uint64_t cell) {
            return static_cast<int16_t>(std::clamp<int32_t>(number(cell), INT16_MIN, INT16_MAX));
        };
        if (panel) panel->fillRect(narrow(a[0]), narrow(a[1]), narrow(a[2]), narrow(a[3]), color(a[4]));
    }
    static void line(wasm_exec_env_t environment, uint64_t* a) {
        IDisplay* panel = display(environment);
        const int32_t x0 = number(a[0]), y0 = number(a[1]), x1 = number(a[2]), y1 = number(a[3]);
        if (panel && inRange({x0, y0, x1, y1})) drawLine(*panel, x0, y0, x1, y1, color(a[4]));
    }
    static void circle(wasm_exec_env_t environment, uint64_t* a) {
        IDisplay* panel = display(environment);
        const int32_t x = number(a[0]), y = number(a[1]), radius = number(a[2]);
        if (panel && inRange({x, y}) && radius <= MaxRadius) drawCircle(*panel, x, y, radius, color(a[3]));
    }
    static void disc(wasm_exec_env_t environment, uint64_t* a) {
        IDisplay* panel = display(environment);
        const int32_t x = number(a[0]), y = number(a[1]), radius = number(a[2]);
        if (panel && inRange({x, y}) && radius <= MaxRadius) fillCircle(*panel, x, y, radius, color(a[3]));
    }
    static void text(wasm_exec_env_t environment, uint64_t* a) {
        IDisplay* panel = display(environment);
        const auto length = static_cast<uint32_t>(a[3]);
        const char* content = memory<const char>(environment, a[2], length);
        const int32_t x = number(a[0]), y = number(a[1]), scale = number(a[5]);
        // A long text that scrolls starts far to the left
        if (!panel || !content || length > MaxText || scale < 1 || scale > MaxScale || !inRange({y}) || x < -1'000'000 || x > MaxCoordinate) return;
        drawText(*panel, x, y, {content, length}, color(a[4]), Fonts::Font5x7, static_cast<uint8_t>(scale));
    }
    static void width(wasm_exec_env_t, uint64_t* a) { a[0] = PanelWidth; }
    static void height(wasm_exec_env_t, uint64_t* a) { a[0] = PanelHeight; }

    static void now(wasm_exec_env_t, uint64_t* a) { a[0] = millis(); }
    static void epochMs(wasm_exec_env_t, uint64_t* a) { a[0] = static_cast<uint64_t>(SystemClock::epochMs()); }
    static void localTime(wasm_exec_env_t environment, uint64_t* a) {
        auto* fields = memory<int32_t>(environment, a[1], 9 * sizeof(int32_t));
        if (!fields) return;
        // The board's time_t has 32 bits
        const auto seconds = static_cast<time_t>(std::clamp<int64_t>(static_cast<int64_t>(a[0]), INT32_MIN, INT32_MAX));
        tm local{};
        localtime_r(&seconds, &local);
        const int32_t values[] = {local.tm_sec, local.tm_min, local.tm_hour, local.tm_mday, local.tm_mon,
                                  local.tm_year, local.tm_wday, local.tm_yday, local.tm_isdst};
        memcpy(fields, values, sizeof(values));
    }
    static void toEpoch(wasm_exec_env_t environment, uint64_t* a) {
        const auto* fields = memory<const int32_t>(environment, a[0], 9 * sizeof(int32_t));
        if (!fields) return;
        // mktime() takes longer the further off these are
        const auto field = [fields](const int i, const int32_t limit) { return std::clamp(fields[i], -limit, limit); };
        tm local{};
        local.tm_sec = field(0, 100'000);
        local.tm_min = field(1, 100'000);
        local.tm_hour = field(2, 10'000);
        local.tm_mday = field(3, 10'000);
        local.tm_mon = field(4, 1000);
        local.tm_year = field(5, 1000);
        local.tm_isdst = -1;  // let mktime() find out
        a[0] = static_cast<uint64_t>(static_cast<int64_t>(mktime(&local)));
    }

    static void httpRequest(wasm_exec_env_t environment, uint64_t* a) {
        const auto length = static_cast<uint32_t>(a[1]);
        if (length > MaxResult) return stop(environment, "request too large");
        const char* request = memory<const char>(environment, a[0], length);
        if (!request) return;
        try {
            a[0] = static_cast<uint32_t>(app(environment)._ask(request, length));
            if (a[0] == 0) stop(environment, "too many requests at once");
        } catch (const std::bad_alloc&) {
            stop(environment, "not enough memory");
        }
    }

    // The answer to a request. Values that aren't there have the number 0

    static const WasmApp::Value* value(const wasm_exec_env_t environment, const uint64_t cell) {
        const std::vector<WasmApp::Value>& values = app(environment)._values;
        const auto node = static_cast<uint32_t>(cell);
        if (!inTime(environment)) return nullptr;
        return node > 0 && node <= values.size() ? &values[node - 1] : nullptr;
    }
    static uint32_t keep(const wasm_exec_env_t environment, WasmApp::Value next) {
        if (next.value.isNull()) return 0;
        std::vector<WasmApp::Value>& values = app(environment)._values;
        if (values.size() >= MaxValues) {
            stop(environment, "too many values read");
            return 0;
        }
        try {
            values.push_back(std::move(next));
        } catch (const std::bad_alloc&) {
            stop(environment, "not enough memory");
            return 0;
        }
        return values.size();
    }
    static WasmApp::Value plain(const JsonVariantConst value) {
        WasmApp::Value next;
        next.value = value;
        return next;
    }
    static void jsonField(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        const auto length = static_cast<uint32_t>(a[2]);
        const char* key = memory<const char>(environment, a[1], length);
        a[0] = from && key && length <= MaxKey ? keep(environment, plain(from->value[JsonString(key, length)])) : 0;
    }
    static void jsonElement(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        a[0] = from ? keep(environment, plain(from->value[static_cast<size_t>(static_cast<uint32_t>(a[1]))])) : 0;
    }
    /// Sets the value to the one its iterators are at. Nulls are passed over, the app couldn't tell them from the end
    static uint32_t settle(const wasm_exec_env_t environment, WasmApp::Value next) {
        for (; next.inArray != next.arrayEnd; ++next.inArray) {
            next.value = *next.inArray;
            if (!next.value.isNull()) return keep(environment, std::move(next));
        }
        for (; next.inObject != next.objectEnd; ++next.inObject) {
            next.value = next.inObject->value();
            next.key = next.inObject->key().c_str();
            if (!next.value.isNull()) return keep(environment, std::move(next));
        }
        return 0;
    }
    static void jsonFirst(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        a[0] = 0;
        if (!from) return;
        const JsonArrayConst list = from->value;
        const JsonObjectConst object = from->value;
        WasmApp::Value first;
        first.inArray = list.begin();
        first.arrayEnd = list.end();
        first.inObject = object.begin();
        first.objectEnd = object.end();
        a[0] = settle(environment, std::move(first));
    }
    static void jsonNext(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        a[0] = 0;
        if (!from) return;
        WasmApp::Value next = *from;
        if (next.inArray != next.arrayEnd) ++next.inArray;
        else if (next.inObject != next.objectEnd) ++next.inObject;
        else return;
        a[0] = settle(environment, std::move(next));
    }
    static uint32_t copyText(const wasm_exec_env_t environment, const char* text, const size_t length, const uint64_t* a) {
        const uint32_t size = std::min<uint32_t>(static_cast<uint32_t>(a[2]), length);
        if (size > 0) {
            if (char* target = memory<char>(environment, a[1], size)) memcpy(target, text, size);
        }
        return length;
    }
    static void jsonText(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        const JsonString text = from ? from->value.as<JsonString>() : JsonString();
        a[0] = text.isNull() ? UINT32_MAX : copyText(environment, text.c_str(), text.size(), a);
    }
    static void jsonKey(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        a[0] = from && from->key ? copyText(environment, from->key, strlen(from->key), a) : UINT32_MAX;
    }
    static void jsonInteger(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        int64_t number = static_cast<int64_t>(a[1]);
        if (from && from->value.is<int64_t>()) {
            number = from->value.as<int64_t>();
        } else if (const char* text = from ? from->value.as<const char*>() : nullptr) {
            char* end = nullptr;
            const long long parsed = strtoll(text, &end, 10);
            if (end != text) number = parsed;
        }
        a[0] = static_cast<uint64_t>(number);
    }
    static void jsonNumber(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        double number;
        memcpy(&number, &a[1], sizeof(number));
        if (from && from->value.is<double>()) number = from->value.as<double>();
        memcpy(&a[0], &number, sizeof(number));
    }
    static void jsonBoolean(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        a[0] = from && from->value.is<bool>() ? from->value.as<bool>() : a[1] != 0;
    }
    static void jsonCompare(wasm_exec_env_t environment, uint64_t* a) {
        const WasmApp::Value* from = value(environment, a[0]);
        const auto length = static_cast<uint32_t>(a[2]);
        const char* other = memory<const char>(environment, a[1], length);
        const JsonString text = from ? from->value.as<JsonString>() : JsonString();
        const std::string_view whole(text.isNull() ? "" : text.c_str(), text.size());
        const std::string_view wanted(other ? other : "", other ? length : 0);
        a[0] = !text.isNull() && other && length <= MaxKey && (a[3] ? whole.find(wanted) != std::string_view::npos : whole == wanted);
    }

    static bool startRuntime() {
        static bool started = false;
        if (started) return true;
        // i: 32 bits, I: 64 bits, F: a double, and the result after the brackets. WAMR keeps the pointer
        static NativeSymbol offered[] = {
            {"log", reinterpret_cast<void*>(log), "(ii)", nullptr},
            {"result", reinterpret_cast<void*>(result), "(ii)", nullptr},
            {"fill", reinterpret_cast<void*>(fill), "(i)", nullptr},
            {"set_pixel", reinterpret_cast<void*>(setPixel), "(iii)", nullptr},
            {"fill_rect", reinterpret_cast<void*>(fillRect), "(iiiii)", nullptr},
            {"draw_line", reinterpret_cast<void*>(line), "(iiiii)", nullptr},
            {"draw_circle", reinterpret_cast<void*>(circle), "(iiii)", nullptr},
            {"fill_circle", reinterpret_cast<void*>(disc), "(iiii)", nullptr},
            {"draw_text", reinterpret_cast<void*>(text), "(iiiiii)", nullptr},
            {"width", reinterpret_cast<void*>(width), "()i", nullptr},
            {"height", reinterpret_cast<void*>(height), "()i", nullptr},
            {"millis", reinterpret_cast<void*>(now), "()i", nullptr},
            {"epoch_ms", reinterpret_cast<void*>(epochMs), "()I", nullptr},
            {"local_time", reinterpret_cast<void*>(localTime), "(Ii)", nullptr},
            {"to_epoch", reinterpret_cast<void*>(toEpoch), "(i)I", nullptr},
            {"http_request", reinterpret_cast<void*>(httpRequest), "(ii)i", nullptr},
            {"json_field", reinterpret_cast<void*>(jsonField), "(iii)i", nullptr},
            {"json_element", reinterpret_cast<void*>(jsonElement), "(ii)i", nullptr},
            {"json_first", reinterpret_cast<void*>(jsonFirst), "(i)i", nullptr},
            {"json_next", reinterpret_cast<void*>(jsonNext), "(i)i", nullptr},
            {"json_text", reinterpret_cast<void*>(jsonText), "(iii)i", nullptr},
            {"json_key", reinterpret_cast<void*>(jsonKey), "(iii)i", nullptr},
            {"json_integer", reinterpret_cast<void*>(jsonInteger), "(iI)I", nullptr},
            {"json_number", reinterpret_cast<void*>(jsonNumber), "(iF)F", nullptr},
            {"json_boolean", reinterpret_cast<void*>(jsonBoolean), "(ii)i", nullptr},
            {"json_compare", reinterpret_cast<void*>(jsonCompare), "(iiii)i", nullptr},
        };
        RuntimeInitArgs options{};
        options.mem_alloc_type = Alloc_With_System_Allocator;
        started = wasm_runtime_full_init(&options) &&
                  wasm_runtime_register_natives_raw("matrix", offered, std::size(offered));
        return started;
    }
};

std::unique_ptr<WasmApp> WasmApp::load(const char* id, const AppPackage::Code& code, Ask ask, std::string& problem,
                                       bool& outOfMemory) {
    std::unique_ptr<WasmApp> app(new WasmApp);
    app->_id = id;
    app->_ask = std::move(ask);
    const CrashGuard guard(id);
    outOfMemory = false;
    if (app->start(code)) return app;
    problem = app->_problem;
    // The runtime's own words for it, and ours
    outOfMemory = problem.find("allocate") != std::string::npos || problem == NotEnoughMemory;
    return nullptr;
}

bool WasmApp::start(const AppPackage::Code& code) {
    char error[96] = {};
    const auto fail = [&](const char* reason) {
        _problem = reason;
        LOGF("Apps: can't start %s: %s\n", _id.c_str(), reason);
        return false;
    };
    if (!WasmHost::startRuntime()) return fail(NotEnoughMemory);

    // The loader changes the program in place
    _code = heap_caps_malloc(code.size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!_code) return fail(NotEnoughMemory);
    memcpy(_code, code.data, code.size);
    const auto module = wasm_runtime_load(static_cast<uint8_t*>(_code), code.size, error, sizeof(error));
    _module = module;
    if (!module) return fail(error);
    if (wasm_runtime_is_underlying_binary_freeable(module)) {
        free(_code);
        _code = nullptr;
    }

    InstantiationArgs options{};
    options.default_stack_size = StackSize;
    options.max_memory_pages = AppPackage::MaxMemoryPages;
    const auto instance = wasm_runtime_instantiate_ex(module, &options, error, sizeof(error));
    _instance = instance;
    if (!instance) return fail(error);
    const auto environment = wasm_runtime_create_exec_env(instance, StackSize);
    _environment = environment;
    if (!environment) return fail(NotEnoughMemory);
    wasm_runtime_set_user_data(environment, this);

    // Exactly these signatures: the runtime puts all that a function returns into call()'s arguments
    const auto has = [instance](const wasm_function_inst_t function, const uint32_t parameters, const uint32_t results) {
        if (!function || wasm_func_get_param_count(function, instance) != parameters ||
            wasm_func_get_result_count(function, instance) != results) {
            return false;
        }
        wasm_valkind_t types[2] = {WASM_I32, WASM_I32};
        wasm_func_get_param_types(function, instance, types);
        if (types[0] != WASM_I32 || types[1] != WASM_I32) return false;
        if (results > 0) wasm_func_get_result_types(function, instance, types);
        return types[0] == WASM_I32;
    };
    constexpr uint32_t Parameters[] = {1, 0, 0, 0, 1, 0, 2, 1};
    for (size_t i = 0; i < ExportCount; ++i) {
        const auto function = wasm_runtime_lookup_function(instance, ExportNames[i]);
        if (!has(function, Parameters[i], i == Input ? 1 : 0)) return fail("It isn't an app for this controller");
        _exports[i] = function;
    }
    // Runs the constructors of the app's global variables
    const auto initialize = wasm_runtime_lookup_function(instance, "_initialize");
    if (initialize && !has(initialize, 0, 0)) return fail("It isn't an app for this controller");
    uint32_t none = 0;
    return !initialize || call(initialize, WorkInstructions, &none, 0);
}

WasmApp::~WasmApp() {
    if (_environment) wasm_runtime_destroy_exec_env(static_cast<wasm_exec_env_t>(_environment));
    if (_instance) wasm_runtime_deinstantiate(static_cast<wasm_module_inst_t>(_instance));
    if (_module) wasm_runtime_unload(static_cast<wasm_module_t>(_module));
    free(_code);
}

bool WasmApp::call(void* function, const int instructions, uint32_t* arguments, const uint32_t count) {
    if (!_problem.empty()) return false;
    const auto environment = static_cast<wasm_exec_env_t>(_environment);
    _calledMs = millis();
    wasm_runtime_set_instruction_count_limit(environment, instructions);
    if (wasm_runtime_call_wasm(environment, static_cast<wasm_function_inst_t>(function), count, arguments)) return true;

    const char* exception = wasm_runtime_get_exception(static_cast<wasm_module_inst_t>(_instance));
    constexpr std::string_view Prefix = "Exception: ";
    std::string_view reason = exception ? exception : "stopped";
    if (reason.substr(0, Prefix.size()) == Prefix) reason.remove_prefix(Prefix.size());
    if (reason == "instruction limit exceeded" || reason == "took too long") reason = "It took too long";
    else if (reason == "unreachable") reason = "It gave up, maybe for lack of memory";
    _problem.assign(reason);
    LOGF("Apps: %s stopped: %s\n", _id.c_str(), _problem.c_str());
    return false;
}

bool WasmApp::call(const Export function, const uint32_t first, const uint32_t second, uint32_t* result) {
    if (!_problem.empty()) return false;
    const CrashGuard guard(_id.c_str());
    uint32_t arguments[2] = {first, second};
    const auto target = static_cast<wasm_function_inst_t>(_exports[function]);
    const uint32_t count = wasm_func_get_param_count(target, static_cast<wasm_module_inst_t>(_instance));
    if (!call(target, function == Render ? DrawInstructions : WorkInstructions, arguments, count)) return false;
    if (result) *result = arguments[0];
    return true;
}

bool WasmApp::pass(const char* data, const size_t size) {
    uint32_t address = 0;
    if (!call(Input, size, 0, &address)) return false;
    if (size == 0) return true;
    const auto instance = static_cast<wasm_module_inst_t>(_instance);
    if (!wasm_runtime_validate_app_addr(instance, address, size)) {
        _problem = "out of memory";
        return false;
    }
    memcpy(wasm_runtime_addr_app_to_native(instance, address), data, size);
    return true;
}

bool WasmApp::configure(const JsonObjectConst settings, JsonDocument& applied) {
    std::string json;
    serializeJson(settings, json);
    if (settings.isNull()) json = "{}";
    _result.clear();
    if (!pass(json.data(), json.size()) || !call(Configure)) return false;
    if (deserializeJson(applied, _result) || !applied.is<JsonObject>()) {
        _problem = "invalid settings";
        return false;
    }
    return true;
}

bool WasmApp::render(IDisplay& display, const uint32_t nowMs) {
    _display = &display;
    const bool drawn = call(Render, nowMs);
    _display = nullptr;
    return drawn;
}

bool WasmApp::answer(const int32_t request, const int status, const JsonDocument* content) {
    if (content) _values.push_back(WasmHost::plain(content->as<JsonVariantConst>()));
    const bool answered = call(HttpDone, request, static_cast<uint32_t>(status));
    std::vector<Value>().swap(_values);
    return answered;
}

#include "tactula_module_sdk.h"
#include <stddef.h>
#include <string.h>

static void put(char* out, size_t capacity, const char* value) {
    size_t n = strlen(value);
    if (n >= capacity) n = capacity - 1;
    memcpy(out, value, n);
    out[n] = 0;
}

extern "C" __attribute__((visibility("default")))
void app_main(int argc, char** argv) {
    if (argc != 1 || !argv || !argv[0]) return;
    const auto* api = reinterpret_cast<const tactula_native_api*>(argv[0]);
    if (api->abi != TACTULA_NATIVE_ABI ||
        api->size < offsetof(tactula_native_api, exchange_call) + sizeof(api->exchange_call) ||
        !api->exchange || !api->exchange_call) return;

    auto& x = *api->exchange;
    switch (api->event) {
    case TACTULA_NATIVE_START:
        put(x.module, sizeof(x.module), "hello-tactula");
        put(x.widget, sizeof(x.widget), "hello");
        put(x.title, sizeof(x.title), "Hello Tactula");
        put(x.icon, sizeof(x.icon), "mdi:hand-wave");
        x.width = 2;
        x.height = 1;
        x.has_progress = 0;
        if (api->exchange_call(TACTULA_X_REGISTER) != 0) return;
        break;
    case TACTULA_NATIVE_TICK:
        put(x.widget, sizeof(x.widget), "hello");
        put(x.value, sizeof(x.value), "Hello!");
        x.progress = -1;
        api->exchange_call(TACTULA_X_PUBLISH);
        break;
    case TACTULA_NATIVE_STOP:
        // No module-owned resources in this example.
        break;
    default:
        break;
    }
}

# Getting started

## 1. Create a module

Use a stable lowercase ID starting with a letter, at most 31 characters, using letters, digits, hyphens or underscores. The directory name, metadata ID, widget registration module ID and ELF identity must agree. Do not use reserved or retired IDs.

```text
modules/hello-tactula/
  extension.json
  hello.cpp
  USER_GUIDE.md
scripts/build-hello-tactula.py
sdk/include/tactula_module_sdk.h
```

Example metadata:

```json
{
  "id": "hello-tactula",
  "name": "Hello Tactula",
  "description": "A simple example widget.",
  "author": "Your name",
  "category": "Utilities",
  "icon": "mdi:hand-wave",
  "boards": ["jc3248w535", "jc8012p4a1c", "waveshare_7b"]
}
```

Use MDI icon names (an unknown glyph falls back to the generic icon). The official publisher requires explicit supported boards and a user guide. A P4 release manifest contains only P4 boards and an S3 manifest only S3 boards. The metadata is read from the same source commit that was built.

## 2. Write the entry point

The ELF entry is a C-linkage `app_main(int argc, char** argv)`. The firmware calls it repeatedly, passing a single argument pointing to a `tactula_native_api`, not an ordinary command-line string. Check ABI, size and needed callbacks before dereferencing. The exchange object is zero-initialised for each invocation except for host-provided context and progress=-1. Strings use fixed-size NUL-terminated buffers. Copy strings with bounded functions; never save the exchange or API pointer.

See [the complete minimal example](examples/hello-tactula.cpp). It registers a text widget on START and publishes a value on TICK. It requires no LVGL imports, no Home Assistant connection and no network access. Use Clock Studio or News source snapshots as examples of more advanced modules.

## 3. Build and load it

Use the matching firmware compile database and cross compiler as described in [Building and releasing](building-and-releasing.md). For local development, copy the example to your module source path and adapt the supplied [build script](examples/build-hello-tactula.py). Do not install a host desktop executable or another architecture's ELF.

Use the device's native module development/upload controls to install a trusted development ELF with the matching ID; packaged binaries carry their ID in a footer. Start it, then add the registered widget through the pages/tiles editor. Fresh installations may need an explicit start. Enable autostart only after testing. For signed catalogue installations use Extensions Manager, not manual replacement.

## 4. Grow the module

Add a persistent renderer if text widgets are not enough. Use settings and selected entity declarations for Home Assistant data, and ACTION events for control. Register the smallest number of projections and avoid fetching data on every frame. The [exchange reference](exchange-reference.md) lists all current operations and [host functions](host-functions.md) explains direct callbacks.

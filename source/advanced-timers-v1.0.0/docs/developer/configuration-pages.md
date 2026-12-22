# Configuration pages and browser hooks

## Prefer the host-generated page

Use MENU, CARD and FIELD during START to register settings. The host generates controls and validates saved values. FIELD_READ reads a saved value, using the selected scope for per-device fields. Fields survive binary updates and are removed with the module. Use WEB_STATUS and LIVE for read-only live data, and a FIELD of kind action to expose a button. On WEB_ACTION the exchange contains the action key in widget and the scope in selection; report success through WEB_ACTION with progress=1. The host checks that the action was registered and that the scope is valid.

## Per-widget entity lists

Starting with Tactula 3.1.0, use WIDGET_ENTITY_LIST after SETTING_ENTITY and widget registration when a widget needs an ordered selection of multiple Home Assistant entities. The host renders add, remove and reorder controls directly in the Dashboard editor's Properties panel and persists the choices with the individual widget. WIDGET_ENTITY_AT reads a slot in the active widget; it does not create HA state subscriptions. Probe the capability before registration, and specify 3.1.0 or later as the minimum firmware when releasing a module that requires it. Other widgets in the same module can continue using single-entity selectors. See [the exchange reference](exchange-reference.md) for limits and arguments.

## Custom pages

For a more complex UI, provide these three files in the module directory:

```text
modules/<id>/web/page.html
modules/<id>/web/page.css
modules/<id>/web/page.js
```

The official builder packages HTML, CSS and JS in that order, followed by a TACTWEB1 trailer (8-byte magic, three little-endian uint32 lengths), then the existing 48-byte TACTMOD1 footer. Each part is at most 32768 bytes, HTML and JS must be non-empty, and no part may contain NUL. The combined packaged ELF must remain within the 512 KiB limit. Use the builder rather than appending trailers by hand.

Register a menu on START. When the page opens, the portal fetches assets from the running module, injects the HTML/CSS and imports its JavaScript module. Export an asynchronous mount function:

```js
export async function mount({ root, menu, isActive, api }) {
  let stopped = false;
  let timer;
  const output = root.querySelector("[data-status]");
  async function refresh() {
    if (stopped || !isActive()) return;
    try {
      const data = await api.status("_");
      if (!stopped && isActive() && output) {
        output.textContent = JSON.stringify(data);
      }
    } catch (err) {
      if (!stopped && isActive() && output) output.textContent = err.message;
    }
    if (!stopped && isActive()) timer = setTimeout(refresh, 2000);
  }
  await refresh();
  return () => {
    stopped = true;
    clearTimeout(timer);
  };
}
```

The example assumes the HTML contains an element with data-status and the module supports global scope "_". Use a valid selected scope when working with per-device settings.

| Portal API | Purpose |
| --- | --- |
| options() | Load the module's available selections. |
| entities() | Load Home Assistant entity choices. |
| status(scope) | Request live values from WEB_STATUS. |
| save(scope, values) | Submit validated module fields as a JSON object. |
| action(scope, action) | Invoke a registered module action. |

The mount return value should be a cleanup function. Stop timers, invalidate in-flight requests and remove external listeners when the portal disposes the page. Check isActive before updating. Keep CSS scoped to your own page, query inside root, and put untrusted values into textContent rather than innerHTML. Do not add external scripts or transmit user credentials. The custom page is trusted code with portal permissions, not a sandbox.

Bambu and Voice Assist contain more advanced pages. Their existing device-specific HTTP endpoints are implementation details, not a generic extension SDK. Prefer the supplied api methods. A new specialised firmware endpoint requires an intentional firmware change and matching SDK documentation.

# System Services

This app uses native clipboard text, URL opening and application preferences through `Ui::system()`. Its controls use the same Rust service API on macOS, iPhone, iPad, Windows, Linux and Android.

Build from the repository root after following [platform setup](../../docs/platforms.md):

```sh
python3 scripts/review-apps.py macos --app system-services
open 'build/review-apps/macos/Eidos System Services.app'
```

The launcher also accepts `ios-simulator`, `ipados-simulator`, `windows`, `linux` and `android`. Use `--device` to install on an Apple simulator or Android device. The application identifier is `dev.eidos.systemservices`.

Choose **Check capabilities** to inspect supported operations. Enter clipboard text, choose **Copy text**, change the field, then choose **Paste text**. These actions use the system clipboard, so copying replaces its current contents. Pasting can trigger a system permission prompt.

Enter a preference key and value, then choose **Save preference**. Close and reopen the app and choose **Load preference** to read it again. **Remove preference** deletes that key. Preferences belong to this application's identifier and contain ordinary strings, not protected credentials.

**Open URL** hands the URL field to the system's registered handler. The default is `https://example.com`. The status reports a typed error if the URL is invalid or the system cannot open it.

**Read then unmount demo** queues a real clipboard read and immediately removes the panel that owns its service handle. Scope cleanup removes the queued request before native execution and suppresses its callback. The result remains visible outside the panel. Turn **Mount cancellation demo** back on to repeat it.

See [System services](../../docs/system-services.md) for callback results, validation, cancellation and platform behavior.

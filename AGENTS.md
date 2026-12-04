# Project conventions

- Use low-effort subagents for implementation. The primary agent owns architecture, review, and integration.
- Keep the framework minimal and modular. Implement platform behavior together for macOS, iOS, iPadOS, Windows, Linux, and Android.
- Use native controls, Taffy layout, and the real compiler and reactive runtime in examples. Do not add example-only framework paths.
- Keep native overhead and high-refresh-rate interaction performance central to design decisions. Distinguish measured framework timings from actual frame presentation.
- Application code uses ordinary Rust, a declarative UI macro, and composable typed signals. Keep graph identifiers out of the application state API.
- Use typed binary batches across the Rust/native boundary. Keep inspection separate from the update path.
- Expose shared widget properties under one Eidos name, regardless of native API spelling. Reserve platform prefixes for genuinely platform-specific capabilities. Widgets must support custom presentation while retaining their interaction and accessibility behavior.
- Use per-app accessibility, instrumentation, and native tools for interaction checks. Do not automate the full screen.
- Do not add a UI component library or migrate Morrow.
- Write documentation for application builders: explain APIs, setup, behavior, and examples. Do not turn docs into implementation reports or mention task instructions or their author.
- Apply the Humanize skill when writing or editing documentation. Use plain technical prose and remove promotional language and change narration.

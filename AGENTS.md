# Project conventions

- Use low-effort subagents for implementation. The primary agent owns architecture, review, and integration.
- Keep the framework minimal and modular. Implement platform behavior together for macOS, iOS, iPadOS, Windows, Linux, and Android.
- Use native controls, Taffy layout, and the real compiler and reactive runtime in examples. Do not add example-only framework paths.
- Keep native overhead and high-refresh-rate interaction performance central to design decisions. Distinguish measured framework timings from actual frame presentation.
- Use per-app accessibility, instrumentation, and native tools for interaction checks. Do not automate the full screen.
- Do not add a UI component library or migrate Morrow.
- Write documentation for application builders: explain APIs, setup, behavior, and examples. Do not turn docs into implementation reports or mention task instructions or their author.
- Apply the Humanize skill when writing or editing documentation. Use plain technical prose and remove promotional language and change narration.

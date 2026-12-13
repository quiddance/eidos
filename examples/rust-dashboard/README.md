# Accounts dashboard

The dashboard creates sample records in memory, so you can run it offline without credentials or data files. Its model has a typed `Vec<Account>` signal, derived summaries, and an enum signal for the selected tab. Changes live only in the current app instance.

The Accounts tab filters by account name or owner, optionally hides paused accounts, and sorts by name or monthly amount. Stable account keys retain rows across sorting. Each row receives a typed signal from `for_each_keyed`, so replacing an account's model updates the existing native controls.

Selecting a row opens its details. Status changes update the row and summary. Removing the selected account also clears the selection in one batch. The Overview tab applies a deterministic monthly update to all records and clears the active filters in the same batch. Reset restores the original sample dataset.

[The source](src/lib.rs) separates the data rules from view construction. `visible_accounts` handles filtering and stable ordering, `summarize` derives totals, and `Dashboard` composes the signals and actions. `overview`, `accounts`, and `account_details` build native primitives through ordinary Rust functions. The `ui!` declaration supplies the outer layout, and scroll containers bound the record list.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-dashboard --target macos --out build/dashboard
python3 scripts/build.py macos build/dashboard
open build/dashboard/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)

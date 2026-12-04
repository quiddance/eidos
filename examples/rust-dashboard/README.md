# Accounts dashboard

A native dashboard backed by deterministic local records. It uses a typed `Vec<Account>` signal, derived summaries, and an enum signal for the selected tab. Changes live only in the current app instance.

The Accounts tab filters by account name or owner, optionally hides paused accounts, and sorts by name or monthly amount. Stable account keys retain rows across sorting. Each row receives a typed signal from `for_each_keyed`, so replacing an account's model updates the existing native controls.

Selecting a row opens its details. Status changes update the row and summary; removing the selected account also clears the selection in one batch. The Overview tab applies a deterministic monthly update to all records and clears the active filters in the same batch. Reset restores the original sample dataset.

[The source](src/lib.rs) separates the data rules from view construction. `visible_accounts` handles filtering and stable ordering, `summarize` derives totals, and `Dashboard` composes the signals and actions. `overview`, `accounts`, and `account_details` build native primitives through ordinary Rust functions. The `ui!` declaration supplies the outer layout, and scroll containers bound the record list.

Generate a native host from the Cargo package:

```sh
cargo run -p eidos-cli -- build examples/rust-dashboard --target macos --out build/dashboard-macos
python3 scripts/build.py macos build/dashboard-macos
```

The dataset is synthetic and needs no network service, credentials, or local files.

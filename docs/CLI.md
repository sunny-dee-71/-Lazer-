# Venture command-line reference

`venture-cli` is the terminal interface to Venture's launcher. It uses the
same launcher core as the desktop window; it is a separate process interface,
not a library or an in-process SDK. On Windows, invoke `venture-cli.exe` and
pass arguments as an argument list (rather than building a shell command).

```text
venture-cli [--json] [--offline] [--language CODE] <command> [arguments]
```

Run `venture-cli --help` for the installed build's help text, or
`venture-cli --version` for its version. The global options can appear before
or after the command:

| Option | Meaning |
|---|---|
| `--json` | Emit JSON for commands with a structured response. Not every successful command emits a JSON value; sign-in remains interactive. |
| `--offline` | Do not connect to Meta. Use saved library data where available. Online-only commands fail with an explanation. |
| `--language CODE` | Select the interface language for this invocation; does not change the saved setting. |
| `--help`, `-h` | Show help. |
| `--version` | Print `Venture <version>`. |

`GAME` can be a game name (or unique part of one), app ID, or package name.
`ACCOUNT` can be the account name, alias, account key, or the number shown by
`accounts`. Quote names and paths containing spaces.

## Accounts and sign-in

Accounts are stored by Venture and persist across CLI invocations. The CLI
does not accept an email/password, access token, or API credential.

```text
venture-cli accounts
venture-cli accounts sign-in [--manual]
venture-cli accounts use ACCOUNT
venture-cli accounts primary ACCOUNT
venture-cli accounts sign-out ACCOUNT
venture-cli accounts remove ACCOUNT [--delete-saves] [--yes]
```

- `accounts` lists signed-in accounts, their key, active/primary state, and
  whether reconnecting is required.
- `accounts sign-in` opens the Meta sign-in window and waits for the user to
  finish. `--manual` instead prints a Meta link for a browser and prompts for
  the `oculus://` address returned by Meta's Continue action. This operation
  requires a terminal and is interactive; it is not an unattended login API.
- `accounts use` changes the active account. `accounts primary` changes the
  primary account.
- `accounts sign-out` removes the account's current sign-in but keeps its
  games and saves on the PC.
- `accounts remove` removes the account from Venture. Saves are kept unless
  `--delete-saves` is also supplied.

For applications, start `accounts sign-in` as a child process and let the
user complete the browser/window flow. Do not try to automate the private
browser callback (`--sign-in-callback`); it is an internal handoff used by
Venture's own sign-in flow, not a supported command.

## Commands

### Library and installs

```text
venture-cli status
venture-cli library [--installed] [--search TEXT]
venture-cli info GAME
venture-cli install GAME [--as ACCOUNT] [--to FOLDER] [--build VERSION|all]
venture-cli builds GAME [--as ACCOUNT]
venture-cli uninstall GAME [--yes]
venture-cli play GAME [--as ACCOUNT|local]
```

- `status` reports Venture version, data and games folders, account status,
  installed game count/size, downloads, and whether the desktop launcher is
  open and managing the queue.
- `library` lists owned and locally installed games. `--installed` filters to
  installed games; `--search` filters by game name.
- `info` shows store details, ownership, install/update status, and add-ons.
- `install` downloads a new game or updates an installed game. `--as` selects
  the owning account; by default Venture selects an account that owns it.
  `--to` installs into a chosen folder instead of the configured games folder.
  `--build VERSION` installs one published build beside other versions;
  `--build all` installs every published build and asks for confirmation.
  A build may be named by version or binary ID; use `builds` to see IDs.
- `builds` lists published versions, binary IDs, channels, and install status.
- `uninstall` removes the game's installed files but keeps saves. Use `--yes`
  to confirm without an interactive prompt.
- `play` starts an installed game and waits until it exits. `--as ACCOUNT`
  selects a Meta account; `--as local` launches without one. Ctrl+C asks the
  game to stop. The process exit code is the game's exit code (or `130` when
  interrupted).

### Downloads and add-ons

```text
venture-cli downloads
venture-cli downloads cancel GAME
venture-cli downloads resume GAME
venture-cli addons GAME [--as ACCOUNT]
venture-cli addons install GAME SKU
venture-cli addons install GAME --all
venture-cli addons remove GAME SKU
```

`downloads` lists queued jobs. `cancel` cancels a game's queued download;
`resume` resumes a paused/failed download and waits for completion. `addons`
lists add-ons and their ownership/install state. `addons install` installs an
owned add-on by SKU, or all owned add-ons with `--all`. `addons remove`
removes an installed add-on.

The desktop launcher owns the download queue while it is open. Install,
import, and queue-management commands that need to control downloads report an
error while the desktop launcher is managing it; close the launcher and retry.

### Import and saves

```text
venture-cli import PATH [--to FOLDER] [--yes]
venture-cli import --headset [--serial SERIAL] [--only PKG,...] [--to FOLDER] [--yes]
venture-cli import-saves GAME --from FOLDER
venture-cli import-saves GAME --headset [--serial SERIAL]
venture-cli export-saves GAME [--serial SERIAL]
```

- `import PATH` scans an APK, folder, or archive for importable games.
- `import --headset` scans a Quest connected through ADB. `--serial` selects
  a device; `--only` limits import to the listed comma-separated package IDs.
- `--to` chooses the destination folder. Import asks for confirmation unless
  `--yes` is given. ADB must be available for headset operations.
- `import-saves` replaces the installed game's save data from a folder or
  headset and keeps replaced data in a backup.
- `export-saves` sends the installed game's saves to a headset; the headset's
  previous saves are backed up first.

### Logs and reports

```text
venture-cli logs GAME [--lines N]
venture-cli report [GAME] [--upload]
```

`logs` prints the end of the last runtime log (40 lines by default).
`report` writes a debug report for the latest run, or for `GAME` if supplied.
`--upload` shares the report as a link that expires after 90 days. The report
removes personal details before sharing.

### Settings

```text
venture-cli settings
venture-cli settings set KEY VALUE
```

Supported `KEY` values and values:

| Key | Values |
|---|---|
| `games-folder` | A path |
| `adb` | A path or `auto` |
| `log-level` | `trace`, `debug`, `info`, `warn`, `error` |
| `console` | `on`, `off` |
| `add-to-steam`, `add-new-to-steam` | `on`, `off` |
| `passthrough` | `on`, `off` |
| `lookup-imports-online` | `on`, `off` |
| `language` | `auto`, `en`, or a language code |
| `color-key` | `off` or six hex digits (`RRGGBB`) |
| `mirror` | `cropped`, `full`, `off` |
| `mirror-eye` | `left`, `right` |
| `pc-audio` | `on`, `off` |
| `match-resolution` | `auto`, `off` |

`settings` displays the current values, including the runtime selection and
library folders. The runtime selection is not currently writable through
`settings set`.

## Process and output contract

- Exit code `0` means success; `1` means an operation failed or was cancelled;
  `2` means invalid usage; `130` means interrupted. `play` returns the game's
  own exit code, so a nonzero result from `play` can be a game result rather
  than a CLI error.
- Errors and warnings are written to stderr. CLI diagnostic logs are written
  under Venture's data folder at `logs/cli-<pid>.log`.
- With `--json`, commands that define structured results print JSON to stdout.
  Depending on the command, the top-level value is an object, array, or no
  value for a successful mutation. Read commands such as `status`, `library`,
  `info`, `builds`, `downloads`, `accounts`, and `settings` provide structured
  results. Avoid parsing the human-readable tables.
- For a child-process integration, pass a list of arguments, capture stdout
  and stderr separately, wait for exit, and parse stdout only when the invoked
  command has a JSON response. Do not assume that every command is
  non-interactive or that every successful mutation returns a JSON object.

### JSON response shapes

The following describes the current CLI response fields (some fields may be
omitted when they do not apply):

| Command | Top-level JSON and fields |
|---|---|
| `status` | Object: `version`, `dataFolder`, `gamesFolder`, `accounts` (`name`, `active`, `primary`, `signedIn`), `installed`, `installedBytes`, `downloads` (`name`, `state`), `launcherOpen`. |
| `library` | Array of games: `id`, `name`, `publisher`, `status`, optional `package`, `owners`, optional `install` (`directory`, `version`, `versionCode`, `complete`, `bytes`), optional `download` (`state`, `done`, `total`, `error`). |
| `info` | One game object as above, plus `latestVersion`, `downloadBytes`, `updateAvailable`, `description`, and `addons` (`sku`, `name`, `owned`, `installed`). |
| `builds` | Array: `version`, `versionCode`, `binaryId`, `channels`, `latest`, `installed`. |
| `downloads` | Array: `id`, `name`, `sku`, `state`, `done`, `total`, `error`, `import`, `account`. |
| `accounts` | Array: `key`, `name`, `alias`, `active`, `primary`, `signedIn`, `needsReconnect`. |
| `settings` | Object keyed by setting name; booleans remain JSON booleans and `library-folders` is an array of paths. |
| `addons GAME` | Array: `sku`, `name`, `owned`, `installed`, `bytes`, `price`, `error`. |
| `logs` | Object: `log` (path), `lines` (array of strings). |
| `report` | Object: `report` (path), optional `url`, optional `error`. |
| `play` | Object: `id`, `name`, `exitCode`, `stopped`, `error`, `log`. |
| `install --build VERSION` | On success, the game object returned by `info`/`library`. |
| `install --build all` | Object: `queued`, `failed` (array of failure strings). |
| Save import/export | Object with game `id`, file/count/byte fields, and `backup` path. Import returns `files`, `skipped`, `bytes`; export returns `files`, `kept`, `bytes`. |
| `import` | Object: `imported` (array of app IDs/package IDs). |

Successful state-changing commands may produce no JSON value in stdout. Sign-in
is interactive and should be handled as a terminal operation, not by waiting
for a JSON response.

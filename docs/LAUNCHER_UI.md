# Venture launcher UI map

This document describes the **Venture desktop launcher**: the location and
purpose of its visible controls, and the visual rules used throughout the
window. It is a guide to the existing interface, not a specification for the
CLI or the separate `build.ps1` utility.

![Venture launcher library with game cards and a selected game](./media/launcher.webp)

## Overall window

The launcher is a resizable, dark desktop window. Its default size is about
1380 × 880 logical pixels; the minimum is about 900 × 620. It scales with the
display DPI and the user's Interface size setting, and keeps the window within
the usable screen area.

The window has two persistent regions:

1. **Sidebar:** a fixed-width rail of about 248 scaled pixels along the left.
2. **Content:** the remaining width, with about 36 pixels of horizontal and
   24 pixels of vertical inner padding. Content pages scroll vertically when
   needed.

On platforms using Venture's custom window decorations, minimize, maximize or
restore, and close controls sit in the upper-right corner. Otherwise, the
platform's normal window frame is used.

### Sidebar, top to bottom

- **Brand:** Venture mark and wordmark, aligned to the page-header height.
- **Primary navigation:** Library, Downloads, Import, Controls, Settings.
  Each is a full-width, 40-pixel pill with an icon and label. The selected
  item has a light fill and dark foreground; hover uses a subtler surface.
- **Download count:** a small blue badge on Downloads while jobs are queued,
  checking, or actively downloading.
- **Account shortcut:** anchored near the bottom. It shows the account avatar,
  name, and a short status such as Online, Offline, or Connect your Meta
  account. Selecting it opens Accounts.

### Shared page and component rules

- Page titles are large and left-aligned. Search, sorting, refresh, or page
  actions share the title row when there is room; otherwise they wrap below it.
- Most content pages use a centered maximum width of about 860 pixels.
  Game details can use up to 1360 pixels; the controls editor can use up to
  1180 pixels.
- Cards group related content on a slightly lighter surface, with rounded
  corners, subtle outlines, and generous internal padding. Section headings
  sit just above their cards.
- Controls are rounded pills. Primary actions are blue; secondary actions use
  neutral raised surfaces; destructive actions use red. Icon-only controls
  have hover tooltips.
- Text uses a clear hierarchy: large page title, section heading, body copy,
  then muted caption/helper text. Typical unscaled sizes are 28, 22, 17, 15,
  14, and 13 pixels respectively.
- Hover, selection, card lift, and toast visibility animate gently. Artwork
  and game logos supply color; the interface chrome stays neutral.

## Pages

### Library

The Library is the default landing page.

- **Header:** “Library” on the left. On the right: Search, Sort by (Name or
  Recently played), and Refresh when refreshing is available.
- **Filters:** All and Installed count chips below the header; Show hidden
  appears when hidden games exist. The selected filter has a light pill fill.
- **Game grid:** responsive columns of cover-art cards with a 16:9 art tile,
  game title, and one quiet status line. Cards are at least about 236 pixels
  wide when space allows.
- **Status overlays:** cloud for not installed, blue update marker for an
  available update, and a progress bar over the artwork during downloads.
  Installed, paused, needs attention, downloading, and playing states are
  described below each cover.
- **Hover and menus:** a hovered card lifts slightly and gets a light focus
  ring. A quick Play or Install action appears over the art; hide/unhide is
  available at the opposite top corner. The context menu contains applicable
  update and hide actions.
- **Empty states:** explain whether the library is loading, filtered, empty,
  or requires sign-in. When relevant, show Refresh library or Sign in with
  Meta as the next action.

Selecting a card opens that game's detail page within the Library section.

### Game details

The detail page starts with a Back to Library control. A soft, tinted version
of the game's artwork fades into the top background.

- On a wide window, a large game image sits on the left and a narrower info
  card on the right. The page is centered and capped at about 1360 pixels.
- Below about 900 pixels of available page width, the image and info card
  stack vertically.
- The info card contains the name, publisher, state badges, installed version
  and size, and a prominent full-width primary action:
  - **Play** when installed.
  - **Install** or **Resume download** when not fully installed.
  - **Quit game** while it is running.
  - **Reconnect to play** if the saved sign-in needs attention.
- Adjacent icon actions expose the install folder and an overflow menu. The
  menu includes relevant operations such as installing another version,
  managing Steam visibility, opening save/game data, linking a store page,
  hiding, or uninstalling.
- Update, owner/account selection, and Mods rows appear when applicable.
- Tabs below the hero are **About**, optionally **Add-ons**, and for an
  installed game **Controls** and **Settings**.
  - About shows the store description and additional details such as
    publisher, version, size, and owner.
  - Add-ons lists owned and available items, their state, and install/remove
    actions.
  - Controls edits per-game controller mappings.
  - Settings contains per-game display/runtime overrides.
- When a game stops unexpectedly, a warning card offers Report issue,
  Copy log, and Show/Hide log.

### Downloads

The Downloads page uses a single centered card containing one row per job.
Each row has a small game thumbnail on the left; title, state, progress,
transferred size, speed, time remaining, and any error in the middle; and
controls on the right.

Active jobs can be paused or cancelled; paused or failed jobs can be resumed.
Queue up/down controls reorder jobs. Completed jobs show a check and can be
removed from the list. When there are no jobs, a centered empty state links
back to Library.

### Import

Import is a vertically stacked page of cards, in this order:

1. **From a headset:** connection/scanning status, Scan headset, and a device
   selector when multiple headsets are available. A list of found apps appears
   after scanning. An Over Wi-Fi address field and Connect action sit below.
2. **From this computer:** Choose folder and Choose APK or ZIP. Found items
   appear as selectable rows with cover/placeholder, app/package, version,
   size, and an importability status.
3. **From your Meta account:** conditionally shown when signed in and online;
   accepts a store link for a game missing from the library.
4. **Save data:** choose an installed game, then import saves from a folder or
   headset, or export them to a headset.

Scanned item lists can include search, selection checkboxes, and a footer with
the selected count and Import action. Importing and scanning show progress or
inline warnings rather than replacing the page.

### Accounts

Accounts opens from the sidebar's bottom shortcut, not the primary nav list.

- With no accounts, show a Connect your Meta account card and a primary
  Sign in with Meta action.
- Otherwise, show a card of account rows. Each row has an avatar, name, status,
  and right-aligned Switch/Sign in/Reconnect action when applicable. An
  overflow menu offers Refresh library, Open at startup, Sign out, and Remove
  from Venture where appropriate.
- The Add account row follows the account list.
- Sign-in progress and Cancel appear beneath the card; manual browser sign-in
  instructions are shown while that flow is waiting.

### Settings

Settings is one long scrollable page, divided into these ordered sections:

1. **Appearance:** interface scale and interface language.
2. **Library:** games folder, ADB path, Steam integration, parallel download
   count, install prompts, and online lookup for imported games.
3. **Display:** global display and mirroring controls.
4. **Runtime:** passthrough mode and optional color-key controls, runtime
   console, game language, texture compression, translated-code caching, and
   update checks.
5. **Troubleshooting:** log detail, Open logs, and Upload debug report.
6. **About:** Venture logo/version and Discord link.

Each section heading sits above a card. Within cards, rows place the setting
name and helper text on the left, with a field, toggle, dropdown, or action
aligned on the right. A thin divider separates rows. Settings apply
immediately; text fields save when editing ends.

### Controls

Controls opens with a controller-profile picker and Reset to defaults in the
page header. The editor maps each Quest input to a host-controller input.
When wide enough, left and right controllers appear side by side in one card;
on a narrow page they become separate stacked cards.

Each controller area pairs a controller image with labeled mapping rows.
Selecting a row opens input choices; conflicts and helpful notes appear below
the controller. Grip toggle is below the mappings. Per-game Controls adds a
Custom controls for this game toggle and a reset-to-player-defaults action.

## Dialogs, notifications, and states

- **Dialogs:** centered, compact, rounded dark panels over the current page.
  They use a title and explanatory text, optional setting rows, a divider, and
  a footer. Cancel/secondary actions sit on the left; the main action is on
  the right. Destructive confirmation uses the danger tone. Install, import,
  save transfer, report, update, and removal flows use this pattern.
- **Toasts:** brief rounded notifications near the bottom-center of the
  content area, with a dismiss icon. They fade after several seconds and stay
  visible while hovered.
- **Progress:** use a spinner for indeterminate work and a blue progress bar
  when the total is known. Keep the affected row/card visible and label its
  current state.
- **Warnings and errors:** inline warning-colored copy stays near the control
  or operation it describes. Do not silently hide a failed operation.
- **Empty/loading states:** preserve the page structure and offer a next step
  when possible; use a spinner and short explanatory label for active work.

## Visual tokens

These are the current dark-theme colors, shown as hex approximations:

| Purpose | Color |
|---|---|
| App background | `#1A1B1E` |
| Card/input surface | `#25262A` |
| Hover/raised surface | `#303236` |
| Pressed/menu surface | `#3C3E43` |
| Primary action blue | `#0064E0` |
| Bright blue hover | `#1A77F2` |
| Main text | `#E4E6EB` |
| Secondary text | `#A8ABB2` |
| Muted hint text | `#7A7E86` |
| Positive state | `#45BD62` |
| Warning state | `#F7B928` |
| Danger state | `#F3425F` |

Use neutral dark grays rather than pure black, and avoid pure white except for
high-contrast labels/icons on selected controls. On Windows, the launcher uses
Segoe UI where available; other platforms prefer Inter/Noto Sans with system
fallbacks. The interface supports multiple languages and a user-adjustable
scale, so labels should wrap or ellipsize without breaking alignment.

## Source of truth

This map follows the current view implementation and theme tokens in
[`src/launcher/ui/views.cpp`](../src/launcher/ui/views.cpp),
[`src/launcher/ui/style.h`](../src/launcher/ui/style.h), and
[`src/launcher/app.cpp`](../src/launcher/app.cpp). If the UI changes, update
this document and the reference screenshot together.

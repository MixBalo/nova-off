# Nova Off for Firefox

Restore Firefox's classic **Proton** interface and keep the **Nova** redesign
off on Linux and Windows.

This is an unofficial community project. It is not affiliated with Mozilla.

## What it does

Nova Off uses two layers:

1. **AutoConfig** (system-wide, inside the Firefox installation)
   - unlocks and locks `browser.nova.enabled=false`
   - unlocks and locks `browser.settings-redesign.enabled=false`
   - sets `browser.aboutaddons.novaThemesPickerEnabled=false`
   - sets `pdfjs.enableNova=false`
   - locks `browser.newtabpage.activity-stream.nova.enabled=false` **only if
     that pref still exists**

2. **Anti-Nova Proton CSS theme** (per profile)
   - a CSS/SVG-only theme that mirrors the old Proton look
   - loaded through `userChrome.css` and `userContent.css`
   - does not depend on `browser.nova.enabled`, so it keeps working after
     Mozilla removes the pref

No Firefox binary or `omni.ja` is patched. The installer only writes
configuration files and profile styles.

## Tested state

Tested on 11 December 2026 with:

- Firefox **162.0** (CachyOS package)
- Firefox **164.0a1** nightly, build `20261211095820`

| Build | `browser.nova.enabled` | New Tab Nova pref | `settings-redesign` | Theme |
|---|---|---|---|---|
| 162.0 | `false`, locked | `false`, locked | `false`, locked | loads |
| 164.0a1 | `false`, locked | pref removed; not recreated | `false`, locked | loads |

In the 164.0a1 test, the theme changed `--tab-border-radius` from `24px`
(Nova) to `8px` (Proton), while the AutoConfig kept the Nova chrome prefs
`false` and locked.

### Why the New Tab pref has a special check

Firefox 164.0a1 removed
`browser.newtabpage.activity-stream.nova.enabled`, but creating and locking
that pref anyway **hangs Firefox startup** in that build. The AutoConfig
therefore uses `getPref()` to test whether the pref exists and skips it when
it is gone. On 162 it still locks the pref to `false`.

## Download

Get the latest files from the
[Releases](https://github.com/MixBalo/nova-off/releases) page:

- `nova-off-linux.sh` - self-contained Linux installer/uninstaller
- `nova-off-windows-x64.exe` - Windows x64 installer/uninstaller
- `SHA256SUMS.txt` - checksums

### Linux

```bash
chmod +x nova-off-linux.sh
./nova-off-linux.sh
```

Run it as your **normal user**, not with `sudo`. It asks for sudo itself when
it needs to write inside `/usr/lib/firefox`.

Useful options:

```bash
./nova-off-linux.sh --dry-run       # show what would change
./nova-off-linux.sh --theme-only    # skip the system AutoConfig
./nova-off-linux.sh --system-only   # skip the CSS theme
./nova-off-linux.sh --uninstall     # undo the changes
./nova-off-linux.sh --help
```

The script auto-detects standard Firefox, profile directories, Snap and
Flatpak profiles. AutoConfig needs a writable Firefox installation; for
Snap/Flatpak the script can still install the theme with `--theme-only`.

### Windows

1. Close Firefox completely.
2. Run `nova-off-windows-x64.exe`.
3. Confirm the UAC prompt. UAC is only needed for the AutoConfig files inside
   the Firefox installation directory; the theme is written to your profile
   without admin rights.
4. Reopen Firefox.

The executable is **unsigned**, so Windows SmartScreen may show a warning.
Choose **More info -> Run anyway**, or build it yourself with
`windows/build.sh`. The source is in this repository and the release includes
SHA-256 checksums.

Useful options:

```powershell
.\nova-off-windows-x64.exe --dry-run
.\nova-off-windows-x64.exe --theme-only
.\nova-off-windows-x64.exe --uninstall
.\nova-off-windows-x64.exe --help
```

## What gets changed

System / Firefox installation:

- `<firefox>/defaults/pref/autoconfig.js`
- `<firefox>/mozilla.cfg`
- existing files are backed up as `*.bak-<timestamp>`

Each Firefox profile:

- `chrome/firefox-proton-anti-nova-theme/`
- `chrome/userChrome.css` gets one `@import` line
- `chrome/userContent.css` gets one `@import` line
- `user.js` gets:
  - `user_pref("svg.context-properties.content.enabled", true);`
  - `user_pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);`
- an existing theme directory is moved to
  `firefox-proton-anti-nova-theme.bak-<timestamp>`

## Uninstall

Linux:

```bash
./nova-off-linux.sh --uninstall
```

Windows:

```powershell
.\nova-off-windows-x64.exe --uninstall
```

The uninstaller moves the theme aside, removes the import lines and the two
profile prefs, and removes only AutoConfig files that contain the
`Firefox Nova Off` marker. Backups are kept.

## Verify

For regular users, open `about:config` and check:

- `browser.nova.enabled` = `false` (locked)
- `browser.settings-redesign.enabled` = `false` (locked)
- `browser.aboutaddons.novaThemesPickerEnabled` = `false`
- `pdfjs.enableNova` = `false`

For developers, the repository includes a headless test:

```bash
python3 tests/verify-autoconfig.py /path/to/firefox/install
```

It copies the AutoConfig into that installation, launches Firefox headlessly
with Marionette, and prints the Nova pref state. Use a copy of Firefox if you
do not want to modify your real installation.

## How it survives Firefox 164+

Firefox 162 locked the Nova prefs to `true` in its defaults. AutoConfig can
unlock and override them. Firefox 164.0a1 still contains
`browser.nova.enabled` and most of the old CSS gated by it, so the AutoConfig
layer still works there today.

The CSS theme is the durable layer. It does not read `browser.nova.enabled`;
it directly overrides the Nova selectors. If a future build removes the pref
and the old gated CSS completely, the theme remains the fallback.

## Known limitations

CSS cannot restore everything. These are rebuilt by JavaScript or live outside
the chrome stylesheets:

- the internal layout of the New Tab Focus Timer and Weather widgets
- the new Clocks widget
- the redesigned `about:preferences` DOM layout
- in-page HTML5 video controls and web Picture-in-Picture overlays

Mozilla can also rename CSS selectors in future releases. If an update breaks
part of the theme, update the vendored theme from upstream or open an issue.

For a fully supported long-term classic UI, Firefox ESR 153 or a classic-UI
fork remains the safest option.

## Build from source

Requirements:

- Linux build: `bash`, `tar`, `gzip`, `base64`
- Windows build: `x86_64-w64-mingw32-gcc`, `x86_64-w64-mingw32-windres`,
  `python3`
- Tests: `python3`

```bash
./linux/build.sh     # dist/nova-off-linux.sh
./windows/build.sh   # dist/nova-off-windows-x64.exe
```

The Linux release script embeds the theme as a base64 tar archive. The Windows
executable embeds the theme and AutoConfig files as RCDATA resources.

## License and legal notes

- This repository is licensed under the **Mozilla Public License 2.0
  (MPL-2.0)**. See [LICENSE](LICENSE).
- The CSS theme in `theme/` is a vendored copy of
  [JibsouX/firefox-proton-anti-nova-theme](https://github.com/JibsouX/firefox-proton-anti-nova-theme),
  also MPL-2.0. See [NOTICE.md](NOTICE.md) for attribution and the exact
  commit.
- **Not affiliated with Mozilla.** Firefox is a trademark of the Mozilla
  Foundation. This project uses the name only to describe compatibility.
- No Firefox binaries, Mozilla logos, or modified `omni.ja` files are
  distributed. The installers change local configuration on the machine where
  they are run.
- The Windows executable is unsigned. Verify the SHA-256 checksum or build it
  from source.
- This is not legal advice. If you redistribute or commercialize this project,
  keep the MPL-2.0 notices and the trademark disclaimer.

## Credits

- Theme: [JibsouX/firefox-proton-anti-nova-theme](https://github.com/JibsouX/firefox-proton-anti-nova-theme)
- AutoConfig approach inspired by the Firefox enterprise configuration
  mechanism and the community write-ups that documented the locked Nova prefs.

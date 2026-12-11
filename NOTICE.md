# Third-party notices

## Firefox Proton Anti-Nova Theme

- **Author:** JibsouX
- **Source:** https://github.com/JibsouX/firefox-proton-anti-nova-theme
- **Vendored commit:** `c4411cd4623a7c162dc82d2cda3458080a31c9dc`
  (11 December 2026, "Fix duplicate line in README regarding MPL-2.0")
- **License:** Mozilla Public License 2.0 (MPL-2.0)
- **Vendored files:** the contents of the upstream `chrome/` directory, copied
  to `theme/`, plus the upstream `README.md` as `theme/README.upstream.md`.
- **Modifications:** none to the CSS or SVG files. The installers add a
  `.nova-off-version` marker file at install time; it is not part of the
  upstream project.

The upstream project states that its original Firefox icons and derived styles
are subject to the MPL-2.0. The full MPL-2.0 text is in [LICENSE](LICENSE).

## Mozilla Firefox

This project is **not affiliated with, endorsed by, or sponsored by Mozilla**.

- Firefox is a trademark of the Mozilla Foundation.
- The project name uses "Firefox" only to describe compatibility.
- No Firefox binaries, Mozilla logos, or modified `omni.ja` archives are
  distributed.
- AutoConfig is a local configuration mechanism. The installers change
  preferences and profile styles on the machine where they are run.

## Nova Off scripts and executable

The Linux installer, Windows installer, build scripts, resource generator, and
tests in this repository are original work by the Nova Off contributors and are
licensed under the MPL-2.0.

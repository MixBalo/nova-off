#!/usr/bin/env bash
# Nova Off for Firefox - Linux installer / uninstaller
#
# This file is built by linux/build.sh into a self-extracting release script.
# It installs:
#   1. a system AutoConfig that unlocks and locks the Nova prefs to false
#   2. the Anti-Nova Proton CSS theme into each Firefox profile
#
# Run it as your normal user. It asks for sudo only when it needs to write
# inside the Firefox installation directory.

if [ -z "${BASH_VERSION:-}" ]; then
  echo "Please run this file with bash, not sh." >&2
  exit 1
fi

set -euo pipefail

APP_NAME="Nova Off"
APP_VERSION="1.0.0"
PAYLOAD_MARKER="__NOVA_OFF_PAYLOAD_BELOW__"

FIREFOX_DIR_ARG=""
THEME_ONLY=0
SYSTEM_ONLY=0
UNINSTALL=0
DRY_RUN=0
ASSUME_YES=0
PROFILE_ARGS=()
PROFILES=()
PAYLOAD_DIR=""

if [ -t 1 ]; then
  C_RESET=$'\033[0m'
  C_BOLD=$'\033[1m'
  C_RED=$'\033[31m'
  C_GREEN=$'\033[32m'
  C_YELLOW=$'\033[33m'
  C_BLUE=$'\033[34m'
else
  C_RESET=""; C_BOLD=""; C_RED=""; C_GREEN=""; C_YELLOW=""; C_BLUE=""
fi

info() { printf '%s\n' "$*"; }
ok()   { printf '%s%s%s\n' "$C_GREEN" "$*" "$C_RESET"; }
warn() { printf '%sWarning:%s %s\n' "$C_YELLOW" "$C_RESET" "$*" >&2; }
die()  { printf '%sError:%s %s\n' "$C_RED" "$C_RESET" "$*" >&2; exit 1; }

usage() {
  cat <<EOF
${C_BOLD}${APP_NAME} ${APP_VERSION}${C_RESET} - restore Firefox's classic Proton UI

Usage:
  ./nova-off-linux.sh [options]

Options:
  --firefox-dir DIR   Firefox installation directory (auto-detected by default)
  --profile DIR       Only install into this profile (can be repeated)
  --theme-only        Install only the CSS theme, skip the system AutoConfig
  --system-only       Install only the AutoConfig, skip the CSS theme
  --uninstall         Undo the changes made by this installer
  --dry-run           Show what would happen without changing anything
  -y, --yes           Do not ask for confirmation
  -h, --help          Show this help
  -V, --version       Show the version

Examples:
  ./nova-off-linux.sh
  ./nova-off-linux.sh --theme-only
  ./nova-off-linux.sh --uninstall
  ./nova-off-linux.sh --firefox-dir /opt/firefox --yes

The script must be run as your normal user, not with sudo. It will ask for
sudo itself when it needs to write the AutoConfig into the Firefox install.
EOF
}

parse_args() {
  while [ "$#" -gt 0 ]; do
    case "$1" in
      --firefox-dir)
        [ "$#" -ge 2 ] || die "--firefox-dir needs a value"
        FIREFOX_DIR_ARG="$2"
        shift 2
        ;;
      --profile)
        [ "$#" -ge 2 ] || die "--profile needs a value"
        PROFILE_ARGS+=("$2")
        shift 2
        ;;
      --theme-only)  THEME_ONLY=1; shift ;;
      --system-only) SYSTEM_ONLY=1; shift ;;
      --uninstall)   UNINSTALL=1; shift ;;
      --dry-run)     DRY_RUN=1; shift ;;
      -y|--yes)      ASSUME_YES=1; shift ;;
      -h|--help)     usage; exit 0 ;;
      -V|--version)  printf '%s %s\n' "$APP_NAME" "$APP_VERSION"; exit 0 ;;
      *) die "Unknown option: $1 (try --help)" ;;
    esac
  done

  if [ "$THEME_ONLY" -eq 1 ] && [ "$SYSTEM_ONLY" -eq 1 ]; then
    die "--theme-only and --system-only cannot be used together"
  fi
}

check_root() {
  if [ "${EUID:-$(id -u)}" -eq 0 ] && [ -n "${SUDO_USER:-}" ]; then
    die "Run this as your normal user, without sudo. It will ask for sudo only when needed."
  fi
}

extract_payload() {
  local line
  line=$(awk -v m="$PAYLOAD_MARKER" '$0 == m { print NR; exit }' "$0")
  [ -n "$line" ] || die "This file has no embedded payload. Download the release file again."

  PAYLOAD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/nova-off.XXXXXX")
  trap 'rm -rf "$PAYLOAD_DIR"' EXIT

  if ! tail -n +"$((line + 1))" "$0" | base64 -d 2>/dev/null | tar -xzf - -C "$PAYLOAD_DIR" 2>/dev/null; then
    rm -rf "$PAYLOAD_DIR"
    PAYLOAD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/nova-off.XXXXXX")
    if ! tail -n +"$((line + 1))" "$0" | base64 -D 2>/dev/null | tar -xzf - -C "$PAYLOAD_DIR" 2>/dev/null; then
      die "Could not unpack the embedded theme."
    fi
  fi

  [ -d "$PAYLOAD_DIR/theme" ] || die "The embedded theme is incomplete."
  [ -f "$PAYLOAD_DIR/autoconfig.js" ] || die "The embedded AutoConfig is incomplete."
  [ -f "$PAYLOAD_DIR/mozilla.cfg" ] || die "The embedded AutoConfig is incomplete."
}

find_firefox_dir() {
  local candidates=() c bin
  [ -n "$FIREFOX_DIR_ARG" ] && candidates+=("$FIREFOX_DIR_ARG")

  bin=$(command -v firefox 2>/dev/null || true)
  if [ -n "$bin" ]; then
    bin=$(readlink -f "$bin" 2>/dev/null || printf '%s' "$bin")
    candidates+=("$(dirname "$bin")")
  fi

  candidates+=(
    /usr/lib/firefox
    /usr/lib64/firefox
    /opt/firefox
    /usr/local/lib/firefox
    "$HOME/firefox"
    /snap/firefox/current/usr/lib/firefox
  )

  for c in "${candidates[@]}"; do
    [ -n "$c" ] || continue
    if [ -f "$c/application.ini" ] || [ -f "$c/omni.ja" ] || [ -x "$c/firefox" ]; then
      (cd "$c" && pwd)
      return 0
    fi
  done
  return 1
}

add_profile() {
  local p="$1" existing
  [ -n "$p" ] || return 0
  [ -d "$p" ] || return 0
  p=$(cd "$p" && pwd)
  for existing in "${PROFILES[@]+"${PROFILES[@]}"}"; do
    [ "$existing" = "$p" ] && return 0
  done
  PROFILES+=("$p")
}

parse_profiles_ini() {
  local ini="$1" dir p isrel
  dir=$(dirname "$ini")

  while IFS=$'\t' read -r p isrel; do
    p=${p%$'\r'}
    isrel=${isrel%$'\r'}
    [ -n "$p" ] || continue
    if [ "$isrel" = "0" ] || [ "${p#/}" != "$p" ]; then
      add_profile "$p"
    else
      add_profile "$dir/$p"
    fi
  done < <(awk '
    function flush() {
      if (inprof && p != "") print p "\t" r
      p = ""; r = 1; inprof = 0
    }
    /^\[/ {
      flush()
      if ($0 ~ /^\[Profile/) inprof = 1
      next
    }
    inprof && /^Path=/       { sub(/^Path=/, ""); p = $0; next }
    inprof && /^IsRelative=/ { sub(/^IsRelative=/, ""); r = $0; next }
    END { flush() }
  ' "$ini")
}

discover_profiles() {
  local root ini d

  if [ "${#PROFILE_ARGS[@]}" -gt 0 ]; then
    for d in "${PROFILE_ARGS[@]}"; do
      [ -d "$d" ] || die "Profile directory not found: $d"
      add_profile "$d"
    done
    [ "${#PROFILES[@]}" -gt 0 ] || die "No usable profiles were found."
    return 0
  fi

  local roots=(
    "$HOME/.mozilla/firefox"
    "$HOME/.config/mozilla/firefox"
    "${XDG_CONFIG_HOME:-$HOME/.config}/mozilla/firefox"
    "$HOME/.var/app/org.mozilla.firefox/.mozilla/firefox"
    "$HOME/.var/app/org.mozilla.firefox/.config/mozilla/firefox"
    "$HOME/snap/firefox/common/.mozilla/firefox"
  )

  for root in "${roots[@]}"; do
    ini="$root/profiles.ini"
    [ -f "$ini" ] && parse_profiles_ini "$ini"
  done

  if [ "${#PROFILES[@]}" -eq 0 ]; then
    for root in "${roots[@]}"; do
      [ -d "$root" ] || continue
      for d in "$root"/*/; do
        [ -d "$d" ] || continue
        if [ -f "$d/prefs.js" ] || [ -f "$d/times.json" ]; then
          add_profile "$d"
        fi
      done
    done
  fi

  [ "${#PROFILES[@]}" -gt 0 ] || die "No Firefox profiles found. Start Firefox once, then run this again, or use --profile DIR."
}

backup_path() {
  local p="$1" ts bak n=1
  [ -e "$p" ] || return 0
  ts=$(date +%Y%m%d-%H%M%S)
  bak="$p.bak-$ts"
  while [ -e "$bak" ]; do
    bak="$p.bak-$ts-$n"
    n=$((n + 1))
  done

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] backup $p -> $bak"
    return 0
  fi

  if [ -w "$(dirname "$p")" ]; then
    cp -a "$p" "$bak"
  else
    command -v sudo >/dev/null 2>&1 || die "sudo is required to back up $p"
    sudo cp -a "$p" "$bak"
  fi
  info "Backed up $p -> $bak"
}

install_system_file() {
  local src="$1" dest="$2"

  if [ -f "$dest" ] && cmp -s "$src" "$dest"; then
    ok "Already current: $dest"
    return 0
  fi

  backup_path "$dest"

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] install $src -> $dest"
    return 0
  fi

  if [ -w "$(dirname "$dest")" ]; then
    install -m 644 "$src" "$dest"
  else
    command -v sudo >/dev/null 2>&1 || die "sudo is required to write $dest"
    sudo mkdir -p "$(dirname "$dest")"
    sudo install -m 644 "$src" "$dest"
  fi
  ok "Installed $dest"
}

install_system() {
  local ffdir="$1" prefdir
  prefdir="$ffdir/defaults/pref"

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] ensure directory $prefdir"
  elif [ ! -d "$prefdir" ]; then
    if [ -w "$ffdir" ]; then
      mkdir -p "$prefdir"
    else
      command -v sudo >/dev/null 2>&1 || die "sudo is required to create $prefdir"
      sudo mkdir -p "$prefdir"
    fi
  fi

  install_system_file "$PAYLOAD_DIR/autoconfig.js" "$prefdir/autoconfig.js"
  install_system_file "$PAYLOAD_DIR/mozilla.cfg" "$ffdir/mozilla.cfg"
}

remove_line() {
  local file="$1" line="$2" tmp
  [ -f "$file" ] || return 0
  grep -qxF "$line" "$file" || return 0

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] remove one line from $file"
    return 0
  fi

  tmp="$file.nova-off.tmp.$$"
  grep -vxF "$line" "$file" > "$tmp" || true
  mv "$tmp" "$file"
}

ensure_import() {
  local file="$1" line="$2" tmp
  if [ -f "$file" ] && grep -qxF "$line" "$file"; then
    return 0
  fi

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] add theme import to $file"
    return 0
  fi

  tmp="$file.nova-off.tmp.$$"
  { printf '%s\n' "$line"; [ -f "$file" ] && cat "$file"; } > "$tmp"
  mv "$tmp" "$file"
}

ensure_pref() {
  local file="$1" line="$2"
  if [ -f "$file" ] && grep -qxF "$line" "$file"; then
    return 0
  fi

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] add a pref to $file"
    return 0
  fi

  touch "$file"
  printf '%s\n' "$line" >> "$file"
}

install_theme() {
  local profile="$1" chrome dest bak n=1
  chrome="$profile/chrome"
  dest="$chrome/firefox-proton-anti-nova-theme"

  if [ "$DRY_RUN" -eq 1 ]; then
    info "[dry-run] install theme in $dest"
  else
    mkdir -p "$chrome"
    if [ -e "$dest" ]; then
      bak="$dest.bak-$(date +%Y%m%d-%H%M%S)"
      while [ -e "$bak" ]; do
        bak="$dest.bak-$(date +%Y%m%d-%H%M%S)-$n"
        n=$((n + 1))
      done
      mv "$dest" "$bak"
      info "Backed up old theme -> $bak"
    fi
    cp -a "$PAYLOAD_DIR/theme" "$dest"
    printf '%s\n' "$APP_VERSION" > "$dest/.nova-off-version"
  fi

  ensure_import "$chrome/userChrome.css" '@import url("firefox-proton-anti-nova-theme/userChrome.css");'
  ensure_import "$chrome/userContent.css" '@import url("firefox-proton-anti-nova-theme/userContent.css");'
  ensure_pref "$profile/user.js" 'user_pref("svg.context-properties.content.enabled", true);'
  ensure_pref "$profile/user.js" 'user_pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);'
}

uninstall_theme() {
  local profile="$1" chrome dest removed
  chrome="$profile/chrome"
  dest="$chrome/firefox-proton-anti-nova-theme"

  if [ -f "$dest/.nova-off-version" ]; then
    if [ "$DRY_RUN" -eq 1 ]; then
      info "[dry-run] move $dest out of the way"
    else
      removed="$dest.removed-$(date +%Y%m%d-%H%M%S)"
      mv "$dest" "$removed"
      info "Moved theme to $removed (delete it when you are happy)"
    fi
  else
    warn "Theme marker not found in $dest; leaving that directory alone."
  fi

  remove_line "$chrome/userChrome.css" '@import url("firefox-proton-anti-nova-theme/userChrome.css");'
  remove_line "$chrome/userContent.css" '@import url("firefox-proton-anti-nova-theme/userContent.css");'
  remove_line "$profile/user.js" 'user_pref("svg.context-properties.content.enabled", true);'
  remove_line "$profile/user.js" 'user_pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);'
}

uninstall_system() {
  local ffdir="$1" dest
  for dest in "$ffdir/mozilla.cfg" "$ffdir/defaults/pref/autoconfig.js"; do
    [ -f "$dest" ] || continue
    if ! grep -q "Firefox Nova Off" "$dest" 2>/dev/null; then
      warn "Not ours, leaving $dest"
      continue
    fi

    backup_path "$dest"
    if [ "$DRY_RUN" -eq 1 ]; then
      info "[dry-run] remove $dest"
    elif [ -w "$(dirname "$dest")" ]; then
      rm -f "$dest"
      ok "Removed $dest"
    else
      command -v sudo >/dev/null 2>&1 || die "sudo is required to remove $dest"
      sudo rm -f "$dest"
      ok "Removed $dest"
    fi
  done
}

confirm() {
  local answer
  [ "$ASSUME_YES" -eq 1 ] && return 0
  [ "$DRY_RUN" -eq 1 ] && return 0

  if [ ! -t 0 ]; then
    die "No terminal for confirmation. Re-run with --yes."
  fi

  printf '%sContinue? [y/N] %s' "$C_BOLD" "$C_RESET"
  read -r answer || true
  case "$answer" in
    y|Y|yes|YES) return 0 ;;
    *) info "Cancelled."; exit 0 ;;
  esac
}

main() {
  local ffdir="" skip_system=0
  check_root
  parse_args "$@"

  if [ "$SYSTEM_ONLY" -eq 0 ]; then
    discover_profiles
  fi

  if [ "$THEME_ONLY" -eq 0 ]; then
    ffdir=$(find_firefox_dir) || die "Firefox installation not found. Use --firefox-dir DIR or --theme-only."
  fi

  if [ -n "$ffdir" ] && { [ "${ffdir#/snap/}" != "$ffdir" ] || [ "${ffdir#/var/lib/flatpak/}" != "$ffdir" ]; }; then
    warn "This Firefox is a Snap/Flatpak build. Its files are read-only, so AutoConfig cannot be installed there."
    warn "The theme can still be installed. Use --theme-only to skip the system step."
    skip_system=1
  fi

  info "${C_BOLD}${APP_NAME} ${APP_VERSION}${C_RESET}"
  info "Mode: $([ "$UNINSTALL" -eq 1 ] && echo uninstall || echo install)"
  [ -n "$ffdir" ] && info "Firefox install: $ffdir"
  if [ "$SYSTEM_ONLY" -eq 0 ]; then
    info "Profiles:"
    local p
    for p in "${PROFILES[@]}"; do
      info "  - $p"
    done
  fi
  [ "$THEME_ONLY" -eq 1 ] && info "Theme only: yes"
  [ "$SYSTEM_ONLY" -eq 1 ] && info "System AutoConfig only: yes"
  [ "$DRY_RUN" -eq 1 ] && info "Dry run: yes"

  if [ "$skip_system" -eq 1 ] && [ "$SYSTEM_ONLY" -eq 1 ]; then
    die "This Firefox build cannot use AutoConfig. Use --theme-only instead."
  fi

  if pgrep -x firefox >/dev/null 2>&1; then
    warn "Firefox is running. Close it completely, then start it again after this script."
  fi

  confirm
  extract_payload

  if [ "$SYSTEM_ONLY" -eq 0 ]; then
    for p in "${PROFILES[@]}"; do
      if [ "$UNINSTALL" -eq 1 ]; then
        uninstall_theme "$p"
      else
        install_theme "$p"
      fi
    done
  fi

  if [ "$THEME_ONLY" -eq 0 ] && [ "$skip_system" -eq 0 ]; then
    if [ "$UNINSTALL" -eq 1 ]; then
      uninstall_system "$ffdir"
    else
      install_system "$ffdir"
    fi
  fi

  if [ "$UNINSTALL" -eq 1 ]; then
    ok "Done. Restart Firefox completely."
  else
    ok "Done. Restart Firefox completely to load the theme and AutoConfig."
    info "If the interface still looks new, use Menu -> Exit (or Ctrl+Shift+Q), then reopen Firefox."
  fi
}

main "$@"
exit 0

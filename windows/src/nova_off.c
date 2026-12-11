/*
 * Nova Off for Firefox - Windows installer / uninstaller
 *
 * Installs:
 *   1. an AutoConfig in the Firefox installation directory that unlocks and
 *      locks the Nova prefs to false
 *   2. the Anti-Nova Proton CSS theme into every Firefox profile
 *
 * The theme and AutoConfig files are embedded as RCDATA resources by
 * windows/build.sh. This program is plain Win32 C and does not need a runtime.
 *
 * License: MPL-2.0. See LICENSE in the repository root.
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0601

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <strsafe.h>

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <wchar.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>

#include "resources_table.h"

#define APP_NAME L"Nova Off"
#define APP_VERSION L"1.0.0"
#define APP_VERSION_UTF8 "1.0.0"
#define PATH_CCH 32768
#define PROFILE_PATH_CCH 1024
#define MAX_PROFILES 64

typedef struct {
  wchar_t paths[MAX_PROFILES][PROFILE_PATH_CCH];
  int count;
} Profiles;

static Profiles g_profiles;
static BOOL g_dry = FALSE;

static void out(const wchar_t *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfwprintf(stdout, fmt, ap);
  va_end(ap);
  fflush(stdout);
}

static void err(const wchar_t *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfwprintf(stderr, fmt, ap);
  va_end(ap);
  fflush(stderr);
}

static BOOL path_exists(const wchar_t *p) {
  return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static BOOL is_dir(const wchar_t *p) {
  DWORD a = GetFileAttributesW(p);
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL is_file(const wchar_t *p) {
  DWORD a = GetFileAttributesW(p);
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL join_path(wchar_t *outbuf, size_t cch, const wchar_t *a, const wchar_t *b) {
  size_t len = wcslen(a);
  if (len > 0 && (a[len - 1] == L'\\' || a[len - 1] == L'/')) {
    return SUCCEEDED(StringCchPrintfW(outbuf, cch, L"%s%s", a, b));
  }
  return SUCCEEDED(StringCchPrintfW(outbuf, cch, L"%s\\%s", a, b));
}

static BOOL ensure_dir(const wchar_t *path) {
  wchar_t tmp[PATH_CCH];
  size_t len, start, i;

  if (g_dry) {
    out(L"[dry-run] create directory %s\n", path);
    return TRUE;
  }
  if (is_dir(path)) return TRUE;
  if (FAILED(StringCchCopyW(tmp, PATH_CCH, path))) return FALSE;

  len = wcslen(tmp);
  if (len == 0) return FALSE;
  start = (len >= 3 && tmp[1] == L':') ? 3 : 1;

  for (i = start; i < len; i++) {
    if (tmp[i] == L'\\' || tmp[i] == L'/') {
      wchar_t saved = tmp[i];
      tmp[i] = 0;
      if (wcslen(tmp) > 0 && !is_dir(tmp)) {
        if (!CreateDirectoryW(tmp, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
          tmp[i] = saved;
          return FALSE;
        }
      }
      tmp[i] = saved;
    }
  }

  if (!is_dir(tmp)) {
    if (!CreateDirectoryW(tmp, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return FALSE;
  }
  return TRUE;
}

static void timestamp(wchar_t *buf, size_t cch) {
  SYSTEMTIME st;
  GetLocalTime(&st);
  StringCchPrintfW(buf, cch, L"%04u%02u%02u-%02u%02u%02u",
                   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

static char *read_all(const wchar_t *path, DWORD *size_out) {
  HANDLE h;
  LARGE_INTEGER li;
  DWORD size, got = 0;
  char *buf;

  h = CreateFileW(path, GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return NULL;

  if (!GetFileSizeEx(h, &li) || li.QuadPart > 32 * 1024 * 1024) {
    CloseHandle(h);
    return NULL;
  }

  size = (DWORD)li.QuadPart;
  buf = (char *)malloc((size_t)size + 1);
  if (!buf) {
    CloseHandle(h);
    return NULL;
  }

  if (size > 0 && !ReadFile(h, buf, size, &got, NULL)) {
    free(buf);
    CloseHandle(h);
    return NULL;
  }
  buf[got] = 0;
  CloseHandle(h);
  if (size_out) *size_out = got;
  return buf;
}

static BOOL write_all(const wchar_t *path, const void *data, DWORD size) {
  HANDLE h;
  DWORD wrote = 0;
  BOOL ok;

  h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                  FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return FALSE;
  ok = WriteFile(h, data, size, &wrote, NULL) && wrote == size;
  CloseHandle(h);
  return ok;
}

static BOOL append_all(const wchar_t *path, const char *data, DWORD size) {
  HANDLE h;
  DWORD wrote = 0;
  BOOL ok;

  h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                  FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return FALSE;
  ok = WriteFile(h, data, size, &wrote, NULL) && wrote == size;
  CloseHandle(h);
  return ok;
}

static BOOL ensure_line(const wchar_t *path, const char *line) {
  DWORD size = 0;
  char *data = read_all(path, &size);
  char buf[2048];
  int n;

  if (data && strstr(data, line)) {
    free(data);
    return TRUE;
  }
  free(data);

  n = snprintf(buf, sizeof(buf), "%s\r\n", line);
  if (n < 0 || (size_t)n >= sizeof(buf)) return FALSE;

  if (g_dry) {
    out(L"[dry-run] add a line to %s\n", path);
    return TRUE;
  }
  return append_all(path, buf, (DWORD)n);
}

static BOOL ensure_import(const wchar_t *path, const char *line) {
  DWORD size = 0;
  char *data = read_all(path, &size);
  char *buf;
  size_t line_len, n;
  BOOL ok;

  if (data && strstr(data, line)) {
    free(data);
    return TRUE;
  }
  if (g_dry) {
    free(data);
    out(L"[dry-run] add an import to %s\n", path);
    return TRUE;
  }

  line_len = strlen(line);
  buf = (char *)malloc(size + line_len + 4);
  if (!buf) {
    free(data);
    return FALSE;
  }

  memcpy(buf, line, line_len);
  n = line_len;
  buf[n++] = '\r';
  buf[n++] = '\n';
  if (data && size > 0) {
    memcpy(buf + n, data, size);
    n += size;
  }

  ok = write_all(path, buf, (DWORD)n);
  free(buf);
  free(data);
  return ok;
}

static BOOL remove_line(const wchar_t *path, const char *line) {
  DWORD size = 0;
  char *data = read_all(path, &size);
  char *outbuf, *p;
  size_t line_len, o = 0;
  BOOL removed = FALSE;

  if (!data) return TRUE;

  line_len = strlen(line);
  outbuf = (char *)malloc((size_t)size + 1);
  if (!outbuf) {
    free(data);
    return FALSE;
  }

  p = data;
  while (*p) {
    char *nl = strchr(p, '\n');
    size_t len = nl ? (size_t)(nl - p) : strlen(p);
    size_t cmp = len;
    if (cmp > 0 && p[cmp - 1] == '\r') cmp--;

    if (cmp == line_len && memcmp(p, line, line_len) == 0) {
      removed = TRUE;
    } else {
      memcpy(outbuf + o, p, len);
      o += len;
      if (nl) outbuf[o++] = '\n';
    }

    if (!nl) break;
    p = nl + 1;
  }

  free(data);

  if (!removed) {
    free(outbuf);
    return TRUE;
  }
  if (g_dry) {
    out(L"[dry-run] remove a line from %s\n", path);
    free(outbuf);
    return TRUE;
  }

  {
    BOOL ok = write_all(path, outbuf, (DWORD)o);
    free(outbuf);
    return ok;
  }
}

static BOOL backup_path(const wchar_t *path) {
  wchar_t ts[32], bak[PATH_CCH];
  int i;

  if (!path_exists(path)) return TRUE;
  timestamp(ts, sizeof(ts) / sizeof(ts[0]));
  StringCchPrintfW(bak, PATH_CCH, L"%s.bak-%s", path, ts);
  for (i = 1; path_exists(bak) && i < 100; i++) {
    StringCchPrintfW(bak, PATH_CCH, L"%s.bak-%s-%d", path, ts, i);
  }

  if (g_dry) {
    out(L"[dry-run] backup %s -> %s\n", path, bak);
    return TRUE;
  }
  if (!CopyFileW(path, bak, FALSE)) {
    err(L"Could not back up %s (error %lu)\n", path, GetLastError());
    return FALSE;
  }
  out(L"Backed up %s\n", bak);
  return TRUE;
}

static BOOL move_dir_aside(const wchar_t *path, const wchar_t *suffix) {
  wchar_t ts[32], dest[PATH_CCH];
  int i;

  if (!path_exists(path)) return TRUE;
  timestamp(ts, sizeof(ts) / sizeof(ts[0]));
  StringCchPrintfW(dest, PATH_CCH, L"%s.%s-%s", path, suffix, ts);
  for (i = 1; path_exists(dest) && i < 100; i++) {
    StringCchPrintfW(dest, PATH_CCH, L"%s.%s-%s-%d", path, suffix, ts, i);
  }

  if (g_dry) {
    out(L"[dry-run] move %s -> %s\n", path, dest);
    return TRUE;
  }
  if (!MoveFileExW(path, dest, 0)) {
    err(L"Could not move %s (error %lu)\n", path, GetLastError());
    return FALSE;
  }
  out(L"Moved %s\n", dest);
  return TRUE;
}

static BOOL file_contains(const wchar_t *path, const char *needle) {
  DWORD size = 0;
  char *data = read_all(path, &size);
  BOOL found = data && strstr(data, needle) != NULL;
  free(data);
  return found;
}

static BOOL can_write_dir(const wchar_t *dir) {
  wchar_t test[PATH_CCH];
  HANDLE h;

  if (g_dry) return TRUE;
  StringCchPrintfW(test, PATH_CCH, L"%s\\.nova-off-write-%lu.tmp",
                   dir, GetCurrentProcessId());
  h = CreateFileW(test, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                  FILE_ATTRIBUTE_TEMPORARY, NULL);
  if (h == INVALID_HANDLE_VALUE) return FALSE;
  CloseHandle(h);
  DeleteFileW(test);
  return TRUE;
}

static BOOL is_elevated(void) {
  BOOL admin = FALSE;
  PSID sid = NULL;
  SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;

  if (AllocateAndInitializeSid(&nt, 2,
                               SECURITY_BUILTIN_DOMAIN_RID,
                               DOMAIN_ALIAS_RID_ADMINS,
                               0, 0, 0, 0, 0, 0, &sid)) {
    CheckTokenMembership(NULL, sid, &admin);
    FreeSid(sid);
  }
  return admin;
}

static BOOL utf8_to_wide(const char *s, wchar_t *outbuf, int cch) {
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, outbuf, cch);
  if (n == 0) {
    n = MultiByteToWideChar(CP_ACP, 0, s, -1, outbuf, cch);
  }
  return n > 0;
}

static void add_profile(Profiles *pl, const wchar_t *p) {
  wchar_t norm[PROFILE_PATH_CCH];
  size_t len;
  int i;

  if (!p || !*p) return;
  if (FAILED(StringCchCopyW(norm, PROFILE_PATH_CCH, p))) return;

  for (wchar_t *q = norm; *q; q++) {
    if (*q == L'/') *q = L'\\';
  }
  len = wcslen(norm);
  while (len > 3 && norm[len - 1] == L'\\') norm[--len] = 0;
  if (!is_dir(norm)) return;

  for (i = 0; i < pl->count; i++) {
    if (_wcsicmp(pl->paths[i], norm) == 0) return;
  }
  if (pl->count < MAX_PROFILES) {
    StringCchCopyW(pl->paths[pl->count], PROFILE_PATH_CCH, norm);
    pl->count++;
  }
}

static void add_ini_profile(Profiles *pl, const wchar_t *dir,
                            const char *path, int isrel) {
  wchar_t wpath[PROFILE_PATH_CCH], full[PROFILE_PATH_CCH];

  if (!path[0]) return;
  if (!utf8_to_wide(path, wpath, PROFILE_PATH_CCH)) return;

  for (wchar_t *q = wpath; *q; q++) {
    if (*q == L'/') *q = L'\\';
  }

  if (isrel || (wpath[0] != L'\\' && !(wcslen(wpath) > 1 && wpath[1] == L':'))) {
    if (!join_path(full, PROFILE_PATH_CCH, dir, wpath)) return;
  } else {
    if (FAILED(StringCchCopyW(full, PROFILE_PATH_CCH, wpath))) return;
  }
  add_profile(pl, full);
}

static void parse_profiles_ini(const wchar_t *ini_path, Profiles *pl) {
  DWORD size = 0;
  char *data = read_all(ini_path, &size);
  wchar_t dir[PATH_CCH];
  wchar_t *slash;
  char *line;
  BOOL in_profile = FALSE, in_install = FALSE;
  char path[PROFILE_PATH_CCH] = "";
  char def[PROFILE_PATH_CCH] = "";
  int isrel = 1;

  if (!data) return;

  StringCchCopyW(dir, PATH_CCH, ini_path);
  slash = wcsrchr(dir, L'\\');
  if (slash) *slash = 0;

  line = data;
  while (line && *line) {
    char *next = strchr(line, '\n');
    size_t len;

    if (next) *next++ = 0;
    len = strlen(line);
    if (len > 0 && line[len - 1] == '\r') line[len - 1] = 0;

    if (line[0] == '[') {
      if (in_profile && path[0]) add_ini_profile(pl, dir, path, isrel);
      in_profile = (strncmp(line, "[Profile", 8) == 0);
      in_install = (strncmp(line, "[Install", 8) == 0);
      path[0] = 0;
      def[0] = 0;
      isrel = 1;
    } else if (in_profile) {
      if (strncmp(line, "Path=", 5) == 0) {
        strncpy(path, line + 5, sizeof(path) - 1);
        path[sizeof(path) - 1] = 0;
      } else if (strncmp(line, "IsRelative=", 11) == 0) {
        isrel = atoi(line + 11);
      }
    } else if (in_install) {
      if (strncmp(line, "Default=", 8) == 0) {
        strncpy(def, line + 8, sizeof(def) - 1);
        def[sizeof(def) - 1] = 0;
      }
    }

    line = next;
  }

  if (in_profile && path[0]) add_ini_profile(pl, dir, path, isrel);
  if (def[0]) add_ini_profile(pl, dir, def, 1);

  free(data);
}

static void scan_profiles_dir(const wchar_t *base, Profiles *pl) {
  wchar_t pdir[PATH_CCH], pattern[PATH_CCH];
  WIN32_FIND_DATAW fd;
  HANDLE h;

  if (!join_path(pdir, PATH_CCH, base, L"Profiles")) return;
  if (!join_path(pattern, PATH_CCH, pdir, L"*")) return;

  h = FindFirstFileW(pattern, &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      wchar_t p[PROFILE_PATH_CCH], prefs[PATH_CCH];
      if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
      if (!join_path(p, PROFILE_PATH_CCH, pdir, fd.cFileName)) continue;
      if (!join_path(prefs, PATH_CCH, p, L"prefs.js")) continue;
      if (is_file(prefs)) add_profile(pl, p);
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

static BOOL get_profiles(Profiles *pl, const wchar_t *override_profile) {
  wchar_t appdata[PATH_CCH], base[PATH_CCH], ini[PATH_CCH];

  if (override_profile) {
    add_profile(pl, override_profile);
    return pl->count > 0;
  }

  if (GetEnvironmentVariableW(L"APPDATA", appdata, PATH_CCH) == 0) return FALSE;
  if (!join_path(base, PATH_CCH, appdata, L"Mozilla\\Firefox")) return FALSE;
  if (!join_path(ini, PATH_CCH, base, L"profiles.ini")) return FALSE;

  if (is_file(ini)) parse_profiles_ini(ini, pl);
  if (pl->count == 0) scan_profiles_dir(base, pl);
  return pl->count > 0;
}

static BOOL has_firefox_exe(const wchar_t *dir) {
  wchar_t p[PATH_CCH];
  if (!join_path(p, PATH_CCH, dir, L"firefox.exe")) return FALSE;
  return is_file(p);
}

static BOOL registry_install_dir(HKEY root, REGSAM view, wchar_t *outbuf, DWORD cch) {
  HKEY hk = NULL;
  wchar_t ver[256];
  wchar_t sub[512];
  DWORD size, type = 0;
  LSTATUS st;
  BOOL ok = FALSE;

  if (RegOpenKeyExW(root, L"SOFTWARE\\Mozilla\\Mozilla Firefox", 0,
                    KEY_READ | view, &hk) != ERROR_SUCCESS) {
    return FALSE;
  }

  size = (DWORD)sizeof(ver);
  st = RegQueryValueExW(hk, L"CurrentVersion", NULL, &type, (BYTE *)ver, &size);
  RegCloseKey(hk);
  if (st != ERROR_SUCCESS) return FALSE;

  StringCchPrintfW(sub, 512, L"SOFTWARE\\Mozilla\\Mozilla Firefox\\%s\\Main", ver);
  if (RegOpenKeyExW(root, sub, 0, KEY_READ | view, &hk) != ERROR_SUCCESS) {
    return FALSE;
  }

  size = cch * (DWORD)sizeof(wchar_t);
  st = RegQueryValueExW(hk, L"Install Directory", NULL, &type, (BYTE *)outbuf, &size);
  RegCloseKey(hk);

  if (st == ERROR_SUCCESS && outbuf[0]) {
    size_t len = wcslen(outbuf);
    while (len > 3 && outbuf[len - 1] == L'\\') outbuf[--len] = 0;
    ok = TRUE;
  }
  return ok;
}

static BOOL find_firefox_dir(wchar_t *outbuf, DWORD cch) {
  static const wchar_t *envs[] = {
    L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432", L"LOCALAPPDATA"
  };
  size_t i;

  if (registry_install_dir(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, outbuf, cch) &&
      has_firefox_exe(outbuf)) return TRUE;
  if (registry_install_dir(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, outbuf, cch) &&
      has_firefox_exe(outbuf)) return TRUE;
  if (registry_install_dir(HKEY_CURRENT_USER, KEY_WOW64_64KEY, outbuf, cch) &&
      has_firefox_exe(outbuf)) return TRUE;
  if (registry_install_dir(HKEY_CURRENT_USER, KEY_WOW64_32KEY, outbuf, cch) &&
      has_firefox_exe(outbuf)) return TRUE;

  for (i = 0; i < sizeof(envs) / sizeof(envs[0]); i++) {
    wchar_t base[PATH_CCH];
    if (GetEnvironmentVariableW(envs[i], base, PATH_CCH) == 0) continue;
    if (!join_path(outbuf, cch, base, L"Mozilla Firefox")) continue;
    if (has_firefox_exe(outbuf)) return TRUE;
  }
  return FALSE;
}

static BOOL extract_resource(int id, const wchar_t *dest) {
  HRSRC hres;
  HGLOBAL h;
  DWORD size;
  void *data;

  if (g_dry) {
    out(L"[dry-run] extract %s\n", dest);
    return TRUE;
  }

  hres = FindResourceW(NULL, MAKEINTRESOURCEW(id), RT_RCDATA);
  if (!hres) {
    err(L"Missing embedded resource %d\n", id);
    return FALSE;
  }
  size = SizeofResource(NULL, hres);
  h = LoadResource(NULL, hres);
  data = h ? LockResource(h) : NULL;
  if (!data) {
    err(L"Could not load embedded resource %d\n", id);
    return FALSE;
  }
  if (!write_all(dest, data, size)) {
    err(L"Could not write %s (error %lu)\n", dest, GetLastError());
    return FALSE;
  }
  return TRUE;
}

static BOOL install_theme_for_profile(const wchar_t *profile) {
  wchar_t chrome[PATH_CCH], dest[PATH_CCH], marker[PATH_CCH];
  wchar_t userchrome[PATH_CCH], usercontent[PATH_CCH], userjs[PATH_CCH];
  BOOL ok = TRUE;
  int i, theme_files = 0;

  if (!join_path(chrome, PATH_CCH, profile, L"chrome")) return FALSE;
  if (!join_path(dest, PATH_CCH, chrome, L"firefox-proton-anti-nova-theme")) return FALSE;

  if (!ensure_dir(chrome)) {
    err(L"Could not create %s (error %lu)\n", chrome, GetLastError());
    return FALSE;
  }

  if (path_exists(dest)) {
    if (!move_dir_aside(dest, L"bak")) return FALSE;
  }

  for (i = 0; i < kResourceCount; i++) {
    if (wcsncmp(kResources[i].path, L"theme/", 6) == 0) theme_files++;
  }

  if (!g_dry) {
    if (!ensure_dir(dest)) {
      err(L"Could not create %s (error %lu)\n", dest, GetLastError());
      return FALSE;
    }

    for (i = 0; i < kResourceCount; i++) {
      const wchar_t *rel;
      wchar_t relwin[PATH_CCH], outfile[PATH_CCH], parent[PATH_CCH];
      wchar_t *slash;

      if (wcsncmp(kResources[i].path, L"theme/", 6) != 0) continue;
      rel = kResources[i].path + 6;
      if (FAILED(StringCchCopyW(relwin, PATH_CCH, rel))) { ok = FALSE; continue; }
      for (wchar_t *q = relwin; *q; q++) {
        if (*q == L'/') *q = L'\\';
      }
      if (!join_path(outfile, PATH_CCH, dest, relwin)) { ok = FALSE; continue; }
      if (FAILED(StringCchCopyW(parent, PATH_CCH, outfile))) { ok = FALSE; continue; }
      slash = wcsrchr(parent, L'\\');
      if (slash) {
        *slash = 0;
        if (!ensure_dir(parent)) { ok = FALSE; continue; }
      }
      if (!extract_resource(kResources[i].id, outfile)) ok = FALSE;
    }

    if (!join_path(marker, PATH_CCH, dest, L".nova-off-version")) return FALSE;
    if (!write_all(marker, APP_VERSION_UTF8 "\r\n",
                   (DWORD)strlen(APP_VERSION_UTF8 "\r\n"))) {
      err(L"Could not write %s\n", marker);
      ok = FALSE;
    }
    out(L"Installed theme (%d files) in %s\n", theme_files, dest);
  } else {
    out(L"[dry-run] install %d theme files in %s\n", theme_files, dest);
  }

  if (!join_path(userchrome, PATH_CCH, chrome, L"userChrome.css")) return FALSE;
  if (!join_path(usercontent, PATH_CCH, chrome, L"userContent.css")) return FALSE;
  if (!join_path(userjs, PATH_CCH, profile, L"user.js")) return FALSE;

  if (!ensure_import(userchrome,
      "@import url(\"firefox-proton-anti-nova-theme/userChrome.css\");")) ok = FALSE;
  if (!ensure_import(usercontent,
      "@import url(\"firefox-proton-anti-nova-theme/userContent.css\");")) ok = FALSE;
  if (!ensure_line(userjs,
      "user_pref(\"svg.context-properties.content.enabled\", true);")) ok = FALSE;
  if (!ensure_line(userjs,
      "user_pref(\"toolkit.legacyUserProfileCustomizations.stylesheets\", true);")) ok = FALSE;

  return ok;
}

static BOOL uninstall_theme_for_profile(const wchar_t *profile) {
  wchar_t chrome[PATH_CCH], dest[PATH_CCH], marker[PATH_CCH];
  wchar_t userchrome[PATH_CCH], usercontent[PATH_CCH], userjs[PATH_CCH];
  BOOL ok = TRUE;

  if (!join_path(chrome, PATH_CCH, profile, L"chrome")) return FALSE;
  if (!join_path(dest, PATH_CCH, chrome, L"firefox-proton-anti-nova-theme")) return FALSE;
  if (!join_path(marker, PATH_CCH, dest, L".nova-off-version")) return FALSE;

  if (is_file(marker)) {
    if (!move_dir_aside(dest, L"removed")) ok = FALSE;
  } else {
    err(L"Theme marker not found in %s; leaving it alone.\n", dest);
  }

  if (!join_path(userchrome, PATH_CCH, chrome, L"userChrome.css")) return FALSE;
  if (!join_path(usercontent, PATH_CCH, chrome, L"userContent.css")) return FALSE;
  if (!join_path(userjs, PATH_CCH, profile, L"user.js")) return FALSE;

  if (!remove_line(userchrome,
      "@import url(\"firefox-proton-anti-nova-theme/userChrome.css\");")) ok = FALSE;
  if (!remove_line(usercontent,
      "@import url(\"firefox-proton-anti-nova-theme/userContent.css\");")) ok = FALSE;
  if (!remove_line(userjs,
      "user_pref(\"svg.context-properties.content.enabled\", true);")) ok = FALSE;
  if (!remove_line(userjs,
      "user_pref(\"toolkit.legacyUserProfileCustomizations.stylesheets\", true);")) ok = FALSE;

  return ok;
}

static BOOL write_embedded(int id, const wchar_t *dest) {
  HRSRC hres;
  HGLOBAL h;
  DWORD size;
  void *data;

  hres = FindResourceW(NULL, MAKEINTRESOURCEW(id), RT_RCDATA);
  if (!hres) {
    err(L"Missing embedded resource %d\n", id);
    return FALSE;
  }
  size = SizeofResource(NULL, hres);
  h = LoadResource(NULL, hres);
  data = h ? LockResource(h) : NULL;
  if (!data) return FALSE;

  if (g_dry) {
    out(L"[dry-run] write %s\n", dest);
    return TRUE;
  }
  if (!backup_path(dest)) return FALSE;
  if (!write_all(dest, data, size)) {
    err(L"Could not write %s (error %lu)\n", dest, GetLastError());
    return FALSE;
  }
  out(L"Installed %s\n", dest);
  return TRUE;
}

static int elevate_self(const wchar_t *ffdir, BOOL uninstall) {
  wchar_t exe[PATH_CCH], params[PATH_CCH + 128];
  SHELLEXECUTEINFOW sei;
  DWORD code = 1;

  if (!GetModuleFileNameW(NULL, exe, PATH_CCH)) return 1;
  StringCchPrintfW(params, PATH_CCH + 128,
                   L"--system-only --firefox-dir \"%s\"%s",
                   ffdir, uninstall ? L" --uninstall" : L"");

  out(L"Requesting administrator rights for the Firefox AutoConfig...\n");
  ZeroMemory(&sei, sizeof(sei));
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"runas";
  sei.lpFile = exe;
  sei.lpParameters = params;
  sei.nShow = SW_SHOWNORMAL;

  if (!ShellExecuteExW(&sei)) {
    DWORD e = GetLastError();
    if (e == ERROR_CANCELLED) {
      err(L"Elevation was cancelled. AutoConfig was not changed.\n");
    } else {
      err(L"Could not elevate (error %lu).\n", e);
    }
    return 1;
  }

  WaitForSingleObject(sei.hProcess, INFINITE);
  GetExitCodeProcess(sei.hProcess, &code);
  CloseHandle(sei.hProcess);

  if (code == 0) {
    out(L"AutoConfig step completed.\n");
    return 0;
  }
  err(L"The elevated step failed (exit code %lu).\n", code);
  return 1;
}

static int install_system(const wchar_t *ffdir, BOOL no_elevate) {
  wchar_t prefdir[PATH_CCH], boot[PATH_CCH], cfg[PATH_CCH];

  if (!can_write_dir(ffdir) && !is_elevated()) {
    if (no_elevate) {
      err(L"Administrator rights are required to write AutoConfig into %s\n", ffdir);
      return 1;
    }
    return elevate_self(ffdir, FALSE);
  }

  if (!join_path(prefdir, PATH_CCH, ffdir, L"defaults\\pref")) return 1;
  if (!join_path(boot, PATH_CCH, prefdir, L"autoconfig.js")) return 1;
  if (!join_path(cfg, PATH_CCH, ffdir, L"mozilla.cfg")) return 1;

  if (!ensure_dir(prefdir)) {
    err(L"Could not create %s (error %lu)\n", prefdir, GetLastError());
    return 1;
  }
  if (!write_embedded(1, boot)) return 1;
  if (!write_embedded(2, cfg)) return 1;
  return 0;
}

static int uninstall_system(const wchar_t *ffdir, BOOL no_elevate) {
  wchar_t boot[PATH_CCH], cfg[PATH_CCH];
  const wchar_t *files[2];
  int i;

  if (!can_write_dir(ffdir) && !is_elevated()) {
    if (no_elevate) {
      err(L"Administrator rights are required to remove AutoConfig from %s\n", ffdir);
      return 1;
    }
    return elevate_self(ffdir, TRUE);
  }

  if (!join_path(boot, PATH_CCH, ffdir, L"defaults\\pref\\autoconfig.js")) return 1;
  if (!join_path(cfg, PATH_CCH, ffdir, L"mozilla.cfg")) return 1;
  files[0] = cfg;
  files[1] = boot;

  for (i = 0; i < 2; i++) {
    if (!is_file(files[i])) continue;
    if (!file_contains(files[i], "Firefox Nova Off")) {
      err(L"Not ours, leaving %s\n", files[i]);
      continue;
    }
    if (!backup_path(files[i])) return 1;
    if (g_dry) {
      out(L"[dry-run] remove %s\n", files[i]);
      continue;
    }
    if (!DeleteFileW(files[i])) {
      err(L"Could not remove %s (error %lu)\n", files[i], GetLastError());
      return 1;
    }
    out(L"Removed %s\n", files[i]);
  }
  return 0;
}

static BOOL firefox_running(void) {
  HANDLE snap;
  PROCESSENTRY32W pe;
  BOOL found = FALSE;

  snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return FALSE;

  ZeroMemory(&pe, sizeof(pe));
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap, &pe)) {
    do {
      if (_wcsicmp(pe.szExeFile, L"firefox.exe") == 0) {
        found = TRUE;
        break;
      }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return found;
}

static void usage(void) {
  out(L"\n" APP_NAME L" " APP_VERSION L" - restore Firefox's classic Proton UI\n\n");
  out(L"Usage:\n");
  out(L"  nova-off-windows-x64.exe [options]\n\n");
  out(L"Options:\n");
  out(L"  --firefox-dir DIR   Firefox installation directory (auto-detected)\n");
  out(L"  --profile DIR       Only install into this profile\n");
  out(L"  --theme-only        Install only the CSS theme\n");
  out(L"  --system-only       Install only the AutoConfig\n");
  out(L"  --uninstall         Undo the changes\n");
  out(L"  --dry-run           Show what would happen without changing anything\n");
  out(L"  --no-elevate        Never ask for administrator rights\n");
  out(L"  -y, --yes           Do not ask for confirmation\n");
  out(L"  --pause             Wait for Enter before exiting\n");
  out(L"  -h, --help          Show this help\n");
  out(L"  -V, --version       Show the version\n\n");
  out(L"The program writes the theme to your profile without admin rights.\n");
  out(L"It asks for administrator rights only for the Firefox AutoConfig.\n");
  out(L"Close Firefox before running this, then reopen it afterwards.\n");
}

int wmain(int argc, wchar_t **argv) {
  BOOL theme_only = FALSE, system_only = FALSE, uninstall = FALSE;
  BOOL no_elevate = FALSE, yes = FALSE, pause_flag = FALSE;
  const wchar_t *ffdir_arg = NULL;
  const wchar_t *profile_arg = NULL;
  wchar_t ffdir[PATH_CCH];
  BOOL ok = TRUE;
  int i;

  SetConsoleOutputCP(CP_UTF8);

  for (i = 1; i < argc; i++) {
    const wchar_t *a = argv[i];
    if (wcscmp(a, L"--help") == 0 || wcscmp(a, L"-h") == 0) {
      usage();
      return 0;
    } else if (wcscmp(a, L"--version") == 0 || wcscmp(a, L"-V") == 0) {
      out(L"%s %s\n", APP_NAME, APP_VERSION);
      return 0;
    } else if (wcscmp(a, L"--firefox-dir") == 0) {
      if (++i >= argc) { err(L"--firefox-dir needs a value\n"); return 1; }
      ffdir_arg = argv[i];
    } else if (wcscmp(a, L"--profile") == 0) {
      if (++i >= argc) { err(L"--profile needs a value\n"); return 1; }
      profile_arg = argv[i];
    } else if (wcscmp(a, L"--theme-only") == 0) {
      theme_only = TRUE;
    } else if (wcscmp(a, L"--system-only") == 0) {
      system_only = TRUE;
    } else if (wcscmp(a, L"--uninstall") == 0) {
      uninstall = TRUE;
    } else if (wcscmp(a, L"--dry-run") == 0) {
      g_dry = TRUE;
    } else if (wcscmp(a, L"--no-elevate") == 0) {
      no_elevate = TRUE;
    } else if (wcscmp(a, L"-y") == 0 || wcscmp(a, L"--yes") == 0) {
      yes = TRUE;
    } else if (wcscmp(a, L"--pause") == 0) {
      pause_flag = TRUE;
    } else {
      err(L"Unknown option: %s (try --help)\n", a);
      return 1;
    }
  }

  if (theme_only && system_only) {
    err(L"--theme-only and --system-only cannot be used together\n");
    return 1;
  }

  out(L"\n%s %s\n", APP_NAME, APP_VERSION);
  out(L"Restores Firefox's classic Proton UI and disables Nova where possible.\n");

  if (firefox_running()) {
    out(L"\nWarning: Firefox is running. Close it completely before continuing.\n");
  }

  if (!system_only) {
    if (profile_arg) {
      add_profile(&g_profiles, profile_arg);
      if (g_profiles.count == 0) {
        err(L"Profile directory not found: %s\n", profile_arg);
        return 1;
      }
    } else if (!get_profiles(&g_profiles, NULL)) {
      err(L"No Firefox profiles found in %%APPDATA%%\\Mozilla\\Firefox.\n");
      err(L"Start Firefox once, then run this again, or use --profile DIR.\n");
      return 1;
    }

    out(L"\nProfiles:\n");
    for (i = 0; i < g_profiles.count; i++) {
      out(L"  - %s\n", g_profiles.paths[i]);
    }
  }

  if (!theme_only) {
    if (ffdir_arg) {
      if (FAILED(StringCchCopyW(ffdir, PATH_CCH, ffdir_arg))) return 1;
      if (!is_dir(ffdir)) {
        err(L"Firefox directory not found: %s\n", ffdir);
        return 1;
      }
    } else if (!find_firefox_dir(ffdir, PATH_CCH)) {
      err(L"Firefox installation not found. Use --firefox-dir DIR or --theme-only.\n");
      return 1;
    }
    out(L"Firefox install: %s\n", ffdir);
  }

  if (!yes && !g_dry) {
    wchar_t answer[16];
    out(L"\nContinue? [y/N] ");
    if (!fgetws(answer, 16, stdin)) return 0;
    if (answer[0] != L'y' && answer[0] != L'Y') {
      out(L"Cancelled.\n");
      return 0;
    }
  }

  if (!system_only) {
    for (i = 0; i < g_profiles.count; i++) {
      BOOL one = uninstall
        ? uninstall_theme_for_profile(g_profiles.paths[i])
        : install_theme_for_profile(g_profiles.paths[i]);
      if (!one) ok = FALSE;
    }
  }

  if (!theme_only) {
    int rc = uninstall
      ? uninstall_system(ffdir, no_elevate)
      : install_system(ffdir, no_elevate);
    if (rc != 0) ok = FALSE;
  }

  if (ok) {
    out(L"\nDone. Restart Firefox completely to load the changes.\n");
  } else {
    out(L"\nFinished with errors. Read the messages above.\n");
  }

  if (pause_flag || argc == 1) {
    out(L"\nPress Enter to exit...");
    fflush(stdout);
    getwchar();
  }

  return ok ? 0 : 1;
}

# Sourced by the Wine helper scripts: finds the Wine launcher and offers stop_server.
# Ubuntu's wine64 package installs /usr/lib/wine/wine64 and /usr/lib/wine/wineserver64 without a
# "wine" command on PATH; Debian's wine package and Wine 10 provide "wine".

find_wine() {
  local c
  for c in wine wine64 /usr/lib/wine/wine64; do
    if command -v "$c" >/dev/null 2>&1; then command -v "$c"; return 0; fi
  done
  return 1
}

WINE=${WINE:-$(find_wine)} || { echo "wine not found" >&2; return 1 2>/dev/null || exit 1; }
export WINE

# Stops the wineserver of the current WINEPREFIX (and only that one).
stop_server() {
  local s
  for s in wineserver wineserver64 /usr/lib/wine/wineserver64; do
    if command -v "$s" >/dev/null 2>&1; then "$s" -k 2>/dev/null || true; return 0; fi
  done
  "$WINE" wineserver -k 2>/dev/null || true
}

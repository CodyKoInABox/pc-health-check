#!/usr/bin/env bash
# Starts the Windows exe under Wine on a virtual X display, optionally runs a diagnosis, sends
# keys and writes a screenshot. Used to check the UI at different DPI settings and by CI.
#
#   tools/wine-screenshot.sh <exe> <out.png> [--dpi 96|144|192] [--run] [--keys "ctrl+Tab ..."] [--screen 1920x1200]
#                                   [--open report.json]
#
# Needs: wine, xvfb-run, xdotool, imagemagick (import). Use a private WINEPREFIX
# (WINEPREFIX=...); the script changes LogPixels in it and stops only that prefix's wineserver.
set -euo pipefail

exe=${1:?exe}; out=${2:?output png}; shift 2
dpi=96; run=0; keys=""; screen=1920x1200; open=""
while [ $# -gt 0 ]; do
  case "$1" in
    --dpi) dpi=$2; shift 2 ;;
    --run) run=1; shift ;;
    --keys) keys=$2; shift 2 ;;
    --screen) screen=$2; shift 2 ;;
    --open) open="Z:$(realpath "$2" | tr / '\\')"; shift 2 ;;  # Wine sees / as drive Z:.
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
done

export WINEPREFIX=${WINEPREFIX:-$HOME/.wine-pchc}
# shellcheck source=wine-env.sh
wine_env="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/wine-env.sh"
. "$wine_env"
export WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml="
fonts='HKLM\System\CurrentControlSet\Hardware Profiles\Current\Software\Fonts'

# The server caches the DPI, so restart it (this prefix's server only) around the registry change.
stop_server; sleep 2
"$WINE" reg add "$fonts" /v LogPixels /t REG_DWORD /d "$dpi" /f >/dev/null 2>&1
stop_server; sleep 2

xvfb-run -a -s "-screen 0 ${screen}x24" bash -c '
  exe=$1; out=$2; run=$3; keys=$4; open=$6
  . "$5"
  if [ -n "$open" ]; then "$WINE" "$exe" --open "$open" >/dev/null 2>&1 &
  else "$WINE" "$exe" >/dev/null 2>&1 &
  fi
  wid=""
  for _ in $(seq 1 40); do
    wid=$(xdotool search --onlyvisible --name "Health Check" 2>/dev/null | head -1 || true)
    [ -n "$wid" ] && break
    sleep 1
  done
  [ -n "$wid" ] || { echo "window did not appear" >&2; exit 3; }
  sleep 2
  xdotool windowfocus "$wid" || true
  if [ "$run" = 1 ]; then
    xdotool key --window "$wid" F5
    sleep 15
  fi
  for k in $keys; do xdotool key --window "$wid" "$k"; sleep 0.7; done
  sleep 1
  import -window root "$out"
  stop_server
' _ "$exe" "$out" "$run" "$keys" "$wine_env" "$open"

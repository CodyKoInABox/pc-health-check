#!/usr/bin/env bash
# Runs `pchc_platform_probe --smoke` under Wine and judges the result.
#
#   tools/ci-wine-smoke.sh <pchc_platform_probe.exe> [log-file]
#
# Exit 0 when the probe passes, or when every FAIL line is a known Wine limitation (those are
# reported as INFO/notice lines, not failures). Any other FAIL line, a crash or a timeout exits 1.
# Wine does not implement everything Windows does, so a Wine run can never prove that a check
# passes on real Windows; it only catches crashes, hangs and regressions in the portable parts.
set -uo pipefail

probe=${1:?probe exe}
log=${2:-smoke.log}
# shellcheck source=wine-env.sh
. "$(dirname "${BASH_SOURCE[0]}")/wine-env.sh"

# Checks whose failure is expected under Wine (pattern matches the text after "FAIL  ").
known_wine_limitations=(
  '^eventlog'                  # Windows Event Log service / EvtQuery is a stub
  '^memory: test results'      # reads the event log
  '^os: firewall'              # INetFwPolicy2 is not implemented
  '^os: update history'        # IUpdateSearcher is not implemented
  '^os: CBS'                   # no component store
  '^cpu: performance counters' # PDH "Processor Information" counters are missing
  '^gpu: DXGI'                 # no GPU/driver under xvfb: DXGI_ERROR_UNSUPPORTED (0x887A0004)
)

timeout 300 "$WINE" "$probe" --smoke >"$log" 2>&1
status=$?
cat "$log"

if [ "$status" -eq 124 ]; then
  echo "::error::smoke run timed out"
  exit 1
fi

unexpected=0
while IFS= read -r line; do
  name=${line#FAIL  }
  known=0
  for re in "${known_wine_limitations[@]}"; do
    if [[ $name =~ $re ]]; then known=1; break; fi
  done
  if [ "$known" = 1 ]; then
    echo "::notice::INFO known Wine limitation: $name"
  else
    echo "::error::unexpected smoke failure: $name"
    unexpected=1
  fi
done < <(grep '^FAIL  ' "$log" || true)

if [ "$unexpected" = 1 ]; then exit 1; fi
if [ "$status" -ne 0 ] && ! grep -q '^FAIL  ' "$log"; then
  echo "::error::probe exited with status $status without a FAIL line (crash?)"
  exit 1
fi
echo "smoke OK (probe exit status $status)"

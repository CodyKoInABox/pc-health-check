# Building

The output is a single static `pc-health-check.exe` (x64). It needs no runtime or installer.

## Windows: Visual Studio 2022 (canonical release build)

Requirements: VS 2022 with **Desktop development with C++** (MSVC v143, Windows 10/11 SDK,
CMake tools). Tested with MSVC 14.44 and SDK 10.0.26100.

**IDE:** *File → Open → Folder…* on the repo. VS picks up `CMakePresets.json`. Select the
`Windows / Visual Studio 2022 (x64)` preset, then the `msvc-release` build preset, and build.

**Command line** (Developer PowerShell for VS 2022):

```powershell
cmake --preset msvc
cmake --build --preset msvc-release
ctest --preset msvc-release
# -> build\msvc\Release\pc-health-check.exe
```

## Linux: cross-compile with mingw-w64

```bash
sudo apt install mingw-w64 cmake ninja-build      # Debian/Ubuntu
cmake --preset mingw-release
cmake --build --preset mingw-release
# -> build/mingw-release/pc-health-check.exe
```

Optional smoke run: `wine build/mingw-release/pc-health-check.exe`. Wine is good enough to
check layout but not hardware data.

## Core unit tests (any OS)

The portable core (model, rules, exporters) has no Windows dependency:

```bash
cmake --preset host-tests
cmake --build --preset host-tests
ctest --preset host-tests
```

To also run the tests with a 16-bit `wchar_t` (as on Windows), cross-build them and run under Wine:

```bash
cmake -S . -B build/mingw-tests -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake \
      -DPCHC_BUILD_TESTS=ON -DCMAKE_EXE_LINKER_FLAGS=-static
cmake --build build/mingw-tests && wine build/mingw-tests/pchc_core_tests.exe
```

## Platform probe and Windows smoke test

`-DPCHC_BUILD_TOOLS=ON` (already set by the `msvc` preset) also builds
`pchc_platform_probe.exe`, a developer console tool that is not part of the shipped app:

```powershell
pchc_platform_probe.exe                              # what the helpers read on this PC
pchc_platform_probe.exe --smoke                      # self-checks, exit code 0 when all pass
pchc_platform_probe.exe --system                     # the system overview exactly as the app shows it
pchc_platform_probe.exe --wmi "SELECT * FROM Win32_BIOS"
pchc_platform_probe.exe --reg "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion" ProductName
```

`ctest --preset msvc-release` runs the smoke test next to the core unit tests. On Linux:
`cmake --preset mingw-release -DPCHC_BUILD_TOOLS=ON`, then `wine build/mingw-release/pchc_platform_probe.exe --smoke`.

## Wine smoke in CI

The `wine-smoke` job (Ubuntu only, `continue-on-error`, so it never blocks a merge) builds the
mingw app and probe, runs `pchc_platform_probe --smoke` and the app itself (with a diagnosis)
under Wine on a virtual X display (xvfb), and uploads `wine-screenshot.png` and `wine-smoke.log`
as the `wine-smoke` artifact. `tools/ci-wine-smoke.sh` accepts the known Wine gaps (event log,
firewall and update APIs, CBS.log, performance counters) as notices; any other FAIL line, a crash
or a timeout fails the job. Locally: `WINEPREFIX=~/wp tools/ci-wine-smoke.sh build/mingw-release/pchc_platform_probe.exe`
and `tools/wine-screenshot.sh build/mingw-release/pc-health-check.exe shot.png --run`.
Wine only catches crashes and regressions in the portable parts; it cannot show that a check
passes on real Windows.

## Notes

- Only the `msvc` preset adds `/DEPENDENTLOADFLAG:0x800` (static imports from System32
  only). Use MSVC builds for releases.
- mingw builds link `msvcrt.dll`, which ships with every Windows version, and nothing
  that is not part of Windows.

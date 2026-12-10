# Releasing

Downloads are the bare `pc-health-check.exe` attached to a GitHub release (no zip to unpack).
The [`release`](../.github/workflows/release.yml) workflow publishes them:

| Link | What it is |
| --- | --- |
| [releases/latest/download/pc-health-check.exe](https://github.com/CodyKoInABox/pc-health-check/releases/latest/download/pc-health-check.exe) | The newest stable release (never the nightly). |
| [releases/download/nightly/pc-health-check.exe](https://github.com/CodyKoInABox/pc-health-check/releases/download/nightly/pc-health-check.exe) | Rolling **nightly** prerelease: rebuilt on every push to `main`, untested. |

Both are built with MSVC on `windows-2022`, the same way as the `windows-msvc` CI job
(shared composite action [`.github/actions/build-msvc-release`](../.github/actions/build-msvc-release)),
and the unit tests run before anything is published.

## Cutting a stable release

Version tags are plain semver without a `v` prefix, for example `0.2.1`.

The app takes its version from `project(pc_health_check VERSION x.y.z ...)` in
[`CMakeLists.txt`](../CMakeLists.txt). It shows up in the window title, the status bar
("Version x.y.z"), the exe's file properties and the exported reports. The workflow refuses to
publish a tag that differs from this version, so bump it first.

1. Open a PR that changes `VERSION` in `CMakeLists.txt` to the new version, wait for green CI
   and merge it.
2. Tag that commit on `main` and push the tag (a normal push, never a force-push):

   ```sh
   git checkout main
   git pull
   git tag 0.2.1
   git push origin 0.2.1
   ```

3. The `release` workflow builds and tests the MSVC release, then creates the GitHub release
   `PC Health Check 0.2.1` with auto-generated notes and `pc-health-check.exe` attached. If a
   release for the tag already exists, it only replaces the exe.
4. Check the [Actions run](https://github.com/CodyKoInABox/pc-health-check/actions/workflows/release.yml)
   and that the stable link above downloads the new exe.

## Nightly

Every push to `main` moves the `nightly` tag to that commit and replaces the exe on the
"Latest main build (nightly)" prerelease. Its notes name the commit. Because it is a
prerelease, it never becomes GitHub's "latest" release. Runs are serialized by a concurrency
group so two pushes can't race.

# PC Health Check

A portable, single-exe Windows utility that runs a deep, **read-only** health check-up of a PC:
hardware sensors and wear (SMART/NVMe, battery, GPU), stability history (WHEA, crashes,
unexpected shutdowns), OS integrity, configuration and bottlenecks. The UI is a compact,
slightly old-school Windows 7-era utility in the spirit of CPU-Z, HWiNFO and CrystalDiskInfo.

- No installer, runtime, internet or account.
- Never changes system settings. Stress tests are opt-in and clearly labeled.
- Never invents numbers: each result is a **confirmed problem**, a **possible problem**,
  **OK**, or **unavailable** (with the reason), and shows the source it came from.
- Exports HTML, JSON and text reports (File > Save Report) so you can compare runs over time;
  see [docs/REPORT-FORMAT.md](docs/REPORT-FORMAT.md). File > Open / Compare Reports shows what
  changed between two saved reports; see [docs/COMPARE.md](docs/COMPARE.md).

Website: <https://codykoinabox.github.io/pc-health-check/> (source in [`site/`](site/)).

Already have a saved JSON report? The [Report Viewer](https://codykoinabox.github.io/pc-health-check/viewer.html) shows it as a modern
dashboard, entirely in your browser (nothing is uploaded).

## Download

Download the bare `pc-health-check.exe` and run it. There is no installer and nothing to unzip.

- **Latest stable release:** [pc-health-check.exe](https://github.com/CodyKoInABox/pc-health-check/releases/latest/download/pc-health-check.exe)
- **Latest main build (nightly, untested):** [pc-health-check.exe](https://github.com/CodyKoInABox/pc-health-check/releases/download/nightly/pc-health-check.exe)

All releases are on the [Releases page](https://github.com/CodyKoInABox/pc-health-check/releases).
See [docs/RELEASING.md](docs/RELEASING.md) for how releases are published.

> Status: early development. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the design
> and roadmap, and [docs/BUILDING.md](docs/BUILDING.md) to build it.

## License

GPL-3.0. See [LICENSE](LICENSE).

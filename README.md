# PC Health Check

A portable, single-exe Windows utility that runs a deep, **read-only** health check-up of a PC:
hardware sensors and wear (SMART/NVMe, battery, GPU), stability history (WHEA, crashes,
unexpected shutdowns), OS integrity, configuration and bottlenecks. The UI is a deliberately
retro Windows 2000/XP utility in the spirit of CPU-Z, Everest/AIDA32 and CrystalDiskInfo.

- No installer, runtime, internet or account.
- Never changes system settings. Stress tests are opt-in and clearly labeled.
- Never invents numbers: each result is a **confirmed problem**, a **possible problem**,
  **OK**, or **unavailable** (with the reason), and shows the source it came from.
- Exports HTML, JSON and text reports (File > Save Report) so you can compare runs over time;
  see [docs/REPORT-FORMAT.md](docs/REPORT-FORMAT.md).

> Status: early development. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the design
> and roadmap, and [docs/BUILDING.md](docs/BUILDING.md) to build it.

## License

GPL-3.0. See [LICENSE](LICENSE).

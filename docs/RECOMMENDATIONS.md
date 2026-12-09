# What you can do (recommendations)

The **What you can do** page lists manual tips for the problems this check-up found. It is
built by `src/core/guide/recommendations.*` from the finished report only.

- **The app never applies a tip.** Every step is for the user to take or skip, and the page says
  so in its first row. No setting, file, driver or service is touched.
- **A tip needs evidence.** Each tip in the table lists triggers: a rule id and the statuses
  that count (by default Problem or Possible problem). The tip is shown only when such a finding
  is in the report, and its "why" quotes those findings (subject and title, which carry the
  measured values), at most five, then "and N more".
- **No invented numbers.** Benefits are qualitative ("the memory runs at the speed you paid
  for"); a test rejects digits in them. No internet links are needed.

Each tip has a title, a one- or two-sentence lead (why it matters), numbered steps, a benefit
and a difficulty: **Easy**, **Moderate** or **Advanced (some risk)** (BIOS settings and
updates, hardware changes).

## Order

Tips whose triggering findings include a Problem come first, then Possible problem, then
Couldn't check, then Note. Ties keep the table order, which puts data safety and stability
before speed and tidiness.

## Table

| Tip | Triggered by | Difficulty |
|---|---|---|
| Back up the files on this drive now | SMART overall, NVMe critical warning / spare / media errors, ATA reallocated / uncorrectable / pending / failing attributes, disk errors (and the disk-errors-and-damage correlation) | Easy |
| Find out why the PC switches off by itself | `stability.unexpected-shutdowns` | Moderate |
| Track down the blue screens | `stability.bugchecks` | Moderate |
| Bring the hardware back to stock settings | WHEA errors (fatal or corrected), GPU ECC errors, optional CPU computation and memory pattern tests | Advanced |
| Check the drive for file system errors | `stability.filesystem-corruption` | Moderate |
| Reseat or replace the drive's data cable | `storage.ata.crc-errors` | Moderate |
| Plan for an SSD that is wearing out | NVMe percentage used, ATA SSD life | Easy |
| Cool the drive down | `storage.temperature` | Moderate |
| Find out why the drive reads slowly | optional disk read test | Moderate |
| Free up space on the drive | `storage.volume.free-space` | Easy |
| Turn on the memory's rated speed profile (XMP / EXPO) | `memory.xmp-speed`, `memory.speed-below-rated` | Advanced |
| Give Windows more room for memory | `memory.commit`, `memory.commit-peak`, `memory.no-pagefile`, `memory.pagefile-small` | Easy |
| Test the memory | `memory.diagnostic-errors` | Moderate |
| Improve cooling | CPU throttling / temperature, optional CPU temperature and clock tests, GPU temperature / throttling | Moderate |
| Restart the PC | `os.pending-reboot` | Easy |
| Repair Windows system files | `os.component-store`, `os.sfc-result` | Moderate |
| Get Windows up to date | `os.update-service`, `os.update-age` | Easy |
| Turn the security protections back on | antivirus, Defender, signatures, firewall, UAC, SMB1, Secure Boot, memory integrity, BitLocker (problems only, not notes) | Easy |
| Activate Windows | `os.activation` | Easy |
| Fix or remove background services that fail | `services.missing-binary`, `services.auto-stopped`, `services.crash-events` | Moderate |
| Turn Windows core services back on | `services.core-disabled` | Moderate |
| Fix devices without a working driver | `devices.no-driver`, `devices.problem-code` | Easy |
| Review the drivers that are not signed | `devices.driver-unsigned` | Moderate |
| Update old drivers | `devices.driver-age`, `gpu.driver-age` | Easy |
| Stop the graphics driver from resetting | `stability.gpu-resets` | Moderate |
| Fix the programs that crash | app crashes, app hangs, reliability index | Easy |
| Consider a BIOS / UEFI update | `config.bios-age`, also as a note (the rule only notes firmware of 5 years or more); quotes the board model | Advanced |
| Let the processor run at full speed | `config.power-plan`, `power.cpu-max-state` | Easy |
| Trim the programs that start with Windows | `config.startup-programs` | Easy |
| Use the display's full refresh rate | `config.display-refresh` | Easy |
| Review the graphics settings | `config.graphics-settings` | Easy |
| Check which slot the card or SSD uses | `config.nvme-link`, `gpu.pcie-link-width` | Advanced |
| Make the network connection reliable | network error counters, driver resets, Wi-Fi signal, configuration, link speed | Moderate |
| Look after the battery | battery wear, cycle count | Easy |
| Use Restart when you want a fresh start | `lifetime.fast-startup-uptime` (a note) | Easy |
| Run the check as administrator | any Couldn't check result that needs administrator rights, in a report taken without them | Easy |

Rules with no tip are listed in `rulesWithoutTip()` with the reason (descriptions of the PC,
roll-ups of findings that have their own tips, and results already listed under Couldn't check
on the Health summary). `tests/recommendations_tests.cpp` fails when a rule is in neither list;
`tests/rule_ids.h` lists the ids that collectors emit outside the rules catalogue.

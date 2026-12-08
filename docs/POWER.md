# Battery and power

The `battery.power` collector reads the battery (if any) and the power-management settings. It
reads only; no power setting, plan or battery alarm is changed.

## What is read

| Fact | Source | Needs admin |
|---|---|---|
| Design and full-charge capacity (mWh), chemistry, cycle count | `IOCTL_BATTERY_QUERY_INFORMATION`, level `BatteryInformation`, on each battery of the SetupAPI battery device interface | No |
| Name, maker, serial (masked to the last four characters), manufacture date | `IOCTL_BATTERY_QUERY_INFORMATION` levels `BatteryDeviceName`, `BatteryManufactureName`, `BatterySerialNumber`, `BatteryManufactureDate` | No |
| Remaining charge, voltage, charge/discharge rate, mains or battery power, state | `IOCTL_BATTERY_QUERY_STATUS` (zero timeout: the current state) | No |
| Wear, charge level | Computed from the above, with the formula as the source | No |
| Processor minimum and maximum state on mains and battery power | `PowerGetActiveScheme`, `PowerReadACValueIndex`, `PowerReadDCValueIndex` | No |
| Fast Startup | `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Power\HiberbootEnabled` | No |
| Sleep states S1-S4, hibernation available, Modern Standby | `GetPwrCapabilities` (`SystemS1`..`SystemS4`, `HiberFilePresent`, `AoAc`) | No |

The active power plan name and "on mains power" come from the processor collector
(`config/power-plan`) and are shown on the same tab; this collector does not read them again.

The battery class driver's three read-only queries (tag, information, status) are the only
IOCTLs that can be sent: the code has no way to send `IOCTL_BATTERY_SET_INFORMATION`. The handle
is opened for reading; read/write is only a fallback if the driver refuses.

Nothing is guessed. A battery that reports capacity in relative units (not mWh) gives no wear
figure; a cycle count of 0 means "not reported"; the unknown markers for voltage, rate and
capacity become Unavailable. A computer with no battery shows **No battery (desktop)** as an
information finding, not as unavailable data.

## Rules

| Rule | Verdict | Where the limit comes from |
|---|---|---|
| `battery.wear` | wear = 1 - full / design; >= 20 % info, >= 40 % possible, >= 60 % confirmed | Both capacities come from the battery. Vendor service guidance (Apple, Dell, HP) treats 80 % of the original capacity as the point of noticeable wear (`thresholds.h`). |
| `battery.cycle-count` | >= 500 cycles info, >= 1000 possible | Heuristic: vendors rate laptop batteries for roughly 300 to 1000 full cycles before about 80 % capacity (Apple documents 1000 for current MacBooks). Never confirmed. |
| `battery.present` | No battery = info | A desktop or a removed battery. |
| `power.cpu-max-state` | Maximum processor state < 100 % on mains power = possible | Setting of the active plan; a cap is sometimes deliberate, so only possible. |
| `power.fast-startup` | On = info | Fast Startup makes Shut down a partial hibernate, so some problems only clear after Restart. |

Kernel-Power events (unexpected shutdowns) belong to the stability checks and are not repeated
here. The Power saver plan on mains power is judged by `config.power-plan`.

## The Power tab

The existing property-list style: batteries (one component each, or "Battery / No battery"),
the power settings and the active plan, each fact with its unit and source.

## Testing

The IOCTL reply parsers, the component builders and the rules are pure and covered by host
tests with synthetic bytes. The SetupAPI battery enumeration, the IOCTLs and the power API calls
need a Windows laptop: under Wine there is no battery and the power plan API is not
implemented, so the probe (`pchc_platform_probe --power`) only shows the honest
"No battery (desktop)" and Unavailable answers.

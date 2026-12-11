#include "core/guide/recommendations.h"

#include <algorithm>

#include "core/guide/health_summary.h"
#include "core/guide/plain_text.h"

namespace pchc::guide {
namespace {

using D = Difficulty;

std::vector<TipRule> buildTable() {
    std::vector<TipRule> t;

    t.push_back({L"backup-failing-drive",
                 {{L"storage.smart.overall"}, {L"storage.nvme.critical-warning"}, {L"storage.nvme.available-spare"},
                  {L"storage.nvme.media-errors"}, {L"storage.ata.reallocated-sectors"}, {L"storage.ata.reported-uncorrectable"},
                  {L"storage.ata.pending-sectors"}, {L"storage.ata.offline-uncorrectable"}, {L"storage.ata.failing-attributes"},
                  {L"stability.correlation.disk-errors-and-drive-damage"}, {L"stability.disk-errors"}},
                 {},
                 D::Easy,
                 L"Back up the files on this drive now",
                 L"The drive reports damage or read errors. Drives that start doing this can get worse without warning.",
                 {L"Copy the files you cannot lose (documents, photos, projects, saves) to another drive, a USB disk or a cloud folder.",
                  L"Until the drive is replaced, avoid filling it up or running long write-heavy jobs on it.",
                  L"Check the drive's warranty with its maker; the Storage page shows its model.",
                  L"Run Start Diagnosis again in a few days: if the counters grow, replace the drive soon."},
                 L"Your files are safe even if the drive fails."});

    t.push_back({L"unexpected-shutdowns",
                 {{L"stability.unexpected-shutdowns"}},
                 {},
                 D::Moderate,
                 L"Check why the PC shut down unexpectedly",
                 L"The PC switched off without shutting down properly. Windows cannot tell why: common causes are a power outage "
                 L"or cut, a held power button or forced reset, a system freeze or crash, and power supply or overheating "
                 L"problems. Sudden switch-offs lose unsaved work and can damage files.",
                 {L"If you know the power went out at those times, you can ignore this. A power outage is a common cause and is "
                  L"not a fault in the PC.",
                  L"If power outages happen often where you are, a UPS (battery backup) keeps the PC running through short cuts "
                  L"and gives you time to save your work and shut down properly.",
                  L"Otherwise, think back: was the power button held down, or had the PC frozen and you had to switch it off? "
                  L"A forced switch-off you did yourself needs no fix.",
                  L"Check the power cable, power strip and wall socket; a loose plug or a failing strip causes exactly this.",
                  L"Open Event Viewer (Win+X > Event Viewer) > Windows Logs > System, choose Filter Current Log and type 41,6008. "
                  L"Kernel-Power 41 and EventLog 6008 entries show when it happened; note what you were doing at those times.",
                  L"If it happens under load (games, renders), clean dust from the fans and filters and check temperatures with your "
                  L"board or GPU maker's tool.",
                  L"If you overclocked the CPU, memory or GPU, go back to default settings for a while and see if it stops.",
                  L"If it keeps happening at random, have the power supply tested or swapped."},
                 L"Fewer sudden switch-offs, less lost work and less risk of damaged files."});

    t.push_back({L"blue-screens",
                 {{L"stability.bugchecks"}},
                 {},
                 D::Moderate,
                 L"Track down the blue screens",
                 L"Windows stopped with an error screen. The stop code and the driver named in it usually point at the cause.",
                 {L"Open the Stability page here and note the stop codes and dates.",
                  L"Install current drivers for the graphics card and the chipset from their makers.",
                  L"Undo any overclock (CPU, memory profile, GPU) and see if the crashes stop.",
                  L"Run the memory test described in the tip \"Test the memory\" if the stop codes change from one crash to the next."},
                 L"A PC that no longer crashes to a blue screen."});

    t.push_back({L"hardware-errors",
                 {{L"stability.whea"}, {L"stability.whea-corrected"}, {L"gpu.ecc-errors"}, {L"active.cpu.computation"},
                  {L"active.memory.patterns"}},
                 {},
                 D::Advanced,
                 L"Bring the hardware back to stock settings",
                 L"The processor, memory or graphics card reported hardware errors, or an optional test computed wrong results. "
                 L"Overclocks, heat or a failing part cause this.",
                 {L"Restart into the BIOS/UEFI setup (usually Del or F2 while starting) and choose Load Optimized Defaults, then "
                  L"Save & Exit. Note your settings first if you want them back.",
                  L"Remove GPU overclocks in the GPU tool you use.",
                  L"Clean dust and check that every fan spins.",
                  L"If errors continue at stock settings, test the parts one at a time (for example one memory module at a time) "
                  L"or ask the maker about warranty."},
                 L"Correct results and fewer crashes; a failing part is found before it gets worse."});

    t.push_back({L"check-filesystem",
                 {{L"stability.filesystem-corruption"}},
                 {},
                 D::Moderate,
                 L"Check the drive for file system errors",
                 L"Windows found damage in the file system, which can lose or corrupt files.",
                 {L"Back up important files first.",
                  L"Open Command Prompt as administrator (Start, type cmd, right-click > Run as administrator).",
                  L"Run chkdsk C: /scan (use the letter of the affected drive). It checks without changing anything.",
                  L"If it reports errors, run chkdsk C: /f. For the Windows drive it asks to run at the next restart; let it finish."},
                 L"Files that open and save reliably."});

    t.push_back({L"sata-cable",
                 {{L"storage.ata.crc-errors"}},
                 {},
                 D::Moderate,
                 L"Reseat or replace the drive's data cable",
                 L"The drive counted transfer errors between the drive and the PC. That is almost always the cable or the port, not "
                 L"the drive itself.",
                 {L"Shut down, switch off the power supply and unplug the PC.",
                  L"Unplug and firmly replug the SATA data cable at both ends, or replace it with a new one.",
                  L"Try another SATA port on the motherboard.",
                  L"The counter never goes down; run Start Diagnosis later and check that it stopped growing."},
                 L"Reliable transfers and no hiccups when the drive is busy."});

    t.push_back({L"drive-wear",
                 {{L"storage.nvme.percentage-used"}, {L"storage.ata.ssd-life"}},
                 {},
                 D::Easy,
                 L"Plan for an SSD that is wearing out",
                 L"The SSD reports that much of its rated write life is used.",
                 {L"Keep regular backups of the files on it.",
                  L"Plan a replacement; the Storage page shows the model and capacity to match.",
                  L"Move big, often rewritten files (downloads, video projects, scratch folders) to another drive if you have one."},
                 L"No surprise when the SSD reaches the end of its life."});

    t.push_back({L"drive-heat",
                 {{L"storage.temperature"}},
                 {},
                 D::Moderate,
                 L"Cool the drive down",
                 L"The drive runs hot. Hot drives slow themselves down and wear faster.",
                 {L"Clean dust from the case and the fans.",
                  L"Make sure air flows over the drive; for an M.2 SSD use the motherboard's heatsink if it has one.",
                  L"Keep the PC out of enclosed spaces and away from heat sources."},
                 L"Full drive speed under load and a longer drive life."});

    t.push_back({L"slow-drive",
                 {{L"active.disk.read-speed"}},
                 {},
                 D::Moderate,
                 L"Find out why the drive reads slowly",
                 L"The optional read test measured a speed far below what this kind of drive should reach.",
                 {L"Check on the Storage page how the drive is connected (bus and link); a USB 2 port or a slow slot limits speed.",
                  L"Leave free space on the drive and run Optimize Drives (Start, type defragment) so Windows can trim an SSD.",
                  L"Look on the drive maker's site for a firmware update tool for your exact model."},
                 L"The drive performs as it should."});

    t.push_back({L"free-space",
                 {{L"storage.volume.free-space"}},
                 {},
                 D::Easy,
                 L"Free up space on the drive",
                 L"The drive is nearly full. Windows needs free space for updates, the page file and temporary files.",
                 {L"Open Settings > System > Storage and clean Temporary files.",
                  L"Uninstall programs and games you no longer use (Settings > Apps).",
                  L"Move large files (videos, old downloads, backups) to another drive."},
                 L"Updates install, programs have room to work, and the drive stays fast."});

    t.push_back({L"enable-memory-profile",
                 {{L"memory.xmp-speed"}, {L"memory.speed-below-rated"}},
                 {},
                 D::Advanced,
                 L"Turn on the memory's rated speed profile (XMP / EXPO)",
                 L"The memory runs slower than the speed it is sold for. Memory kits need their profile (XMP, DOCP or EXPO) turned "
                 L"on in the BIOS to reach it.",
                 {L"If the PC has unexplained shutdowns or crashes, solve those first: a faster memory profile can make them worse.",
                  L"Restart into the BIOS/UEFI setup (usually Del or F2 while starting).",
                  L"Find the memory profile setting (named XMP, Extreme Memory Profile, DOCP or EXPO) and choose Profile 1.",
                  L"Save & Exit. If the PC does not start, most boards return to safe settings after a few failed attempts; "
                  L"otherwise clear the CMOS as the board manual explains.",
                  L"Use the PC normally for a few days; if it crashes, turn the profile off again."},
                 L"The memory runs at the speed you paid for, which helps games and memory-heavy work."});

    t.push_back({L"memory-commit",
                 {{L"memory.commit"}, {L"memory.commit-peak"}, {L"memory.no-pagefile"}, {L"memory.pagefile-small"}},
                 {},
                 D::Easy,
                 L"Give Windows more room for memory",
                 L"Windows can give programs only as much memory as RAM plus the page file. This PC reached that limit, or its "
                 L"page file is set too small; at the limit programs can freeze, crash or refuse to open.",
                 {L"Open Task Manager (Ctrl+Shift+Esc) > Processes and sort by Memory to see which programs use the most.",
                  L"Close programs and browser tabs you are not using, and check for programs that grow without limit.",
                  L"Let Windows size the page file: Start, type \"Adjust the appearance and performance of Windows\" > Advanced > "
                  L"Virtual memory > Change, tick \"Automatically manage paging file size for all drives\", OK and restart.",
                  L"Keep enough free space on the Windows drive for the page file to grow.",
                  L"If it still happens with your normal workload, adding RAM is the lasting fix."},
                 L"Fewer freezes and \"out of memory\" errors when many programs are open."});

    t.push_back({L"memory-test",
                 {{L"memory.diagnostic-errors"}},
                 {},
                 D::Moderate,
                 L"Test the memory",
                 L"Windows Memory Diagnostic found errors. Faulty memory causes random crashes and corrupt files.",
                 {L"Start, type mdsched, choose Restart now and check for problems.",
                  L"If errors show up again, test with one memory module installed at a time to find the faulty one.",
                  L"Turn off any memory profile (XMP / EXPO) and test again; if errors stop, the profile was not stable."},
                 L"A faulty memory module is found instead of causing random crashes."});

    t.push_back({L"cooling",
                 {{L"cpu.thermal-throttling"}, {L"cpu.temperature"}, {L"active.cpu.temperature"}, {L"active.cpu.clock"},
                  {L"gpu.temperature"}, {L"gpu.throttling"}},
                 {},
                 D::Moderate,
                 L"Improve cooling",
                 L"A processor or graphics card ran hot or slowed itself down to stay cool.",
                 {L"Clean dust from the fans, heatsinks and filters (switch off and unplug first; hold fans still while blowing air).",
                  L"Check that every fan spins and that the case has room to breathe.",
                  L"Make sure the cooler is firmly mounted; an old cooler may need new thermal paste (Advanced).",
                  L"For a laptop, use it on a hard surface and keep the vents clear."},
                 L"Full speed under load, less fan noise and longer hardware life."});

    t.push_back({L"pending-restart",
                 {{L"os.pending-reboot"}},
                 {},
                 D::Easy,
                 L"Restart the PC",
                 L"Windows is waiting for a restart to finish updates or installs. Until then some changes are half done.",
                 {L"Save your work.",
                  L"Start > Power > Restart. Use Restart, not Shut down: with Fast Startup, Shut down does not finish pending work.",
                  L"Run Start Diagnosis again afterwards to confirm the restart is no longer pending."},
                 L"Updates and installs are completed and Windows starts clean."});

    t.push_back({L"repair-windows-files",
                 {{L"os.component-store"}, {L"os.sfc-result"}},
                 {},
                 D::Moderate,
                 L"Repair Windows system files",
                 L"Windows' own files or its component store are damaged, which can break updates and features.",
                 {L"Open Command Prompt as administrator (Start, type cmd, right-click > Run as administrator).",
                  L"Run DISM /Online /Cleanup-Image /RestoreHealth and wait for it to finish (it may download files from Windows Update).",
                  L"Then run sfc /scannow.",
                  L"Restart and run Start Diagnosis again."},
                 L"Updates install again and Windows features work as designed."});

    t.push_back({L"windows-update",
                 {{L"os.update-service"}, {L"os.update-age"}},
                 {},
                 D::Easy,
                 L"Get Windows up to date",
                 L"Windows has not installed updates for a long time or its update service is turned off.",
                 {L"Open Settings > Windows Update and choose Check for updates.",
                  L"If the update service was disabled, set Windows Update back to Manual in Services (Win+R, services.msc).",
                  L"Restart when asked."},
                 L"Security fixes and bug fixes from Microsoft."});

    t.push_back({L"security-protection",
                 {{L"security.antivirus"}, {L"security.defender"}, {L"security.defender-signatures"}, {L"security.firewall"},
                  {L"security.uac"}, {L"security.smb1"}, {L"security.secure-boot"}, {L"security.memory-integrity"},
                  {L"security.bitlocker"}},
                 {},
                 D::Easy,
                 L"Turn the security protections back on",
                 L"A Windows protection is off or out of date.",
                 {L"Open Windows Security (Start, type Windows Security) and fix every item marked with a warning: virus protection, "
                  L"firewall and updates of the virus definitions.",
                  L"For User Account Control: Start, type UAC, and set the slider back to the default level.",
                  L"For SMB1: Start, type \"Turn Windows features on or off\" and untick SMB 1.0/CIFS File Sharing Support, unless an "
                  L"old device needs it.",
                  L"Secure Boot and encryption are changed in the BIOS and in Settings; read your PC maker's instructions first."},
                 L"Better protection against malware and theft of data."});

    t.push_back({L"activate-windows",
                 {{L"os.activation"}},
                 {},
                 D::Easy,
                 L"Activate Windows",
                 L"Windows is not activated, so some settings are locked and reminders appear.",
                 {L"Open Settings > System > Activation and follow the troubleshooter, or enter your product key."},
                 L"All personalisation settings unlocked and no activation reminders."});

    t.push_back({L"services-left-behind",
                 {{L"services.missing-binary"}, {L"services.auto-stopped"}, {L"services.crash-events"}},
                 {},
                 D::Moderate,
                 L"Fix or remove background services that fail",
                 L"Background services from installed programs keep failing, or point to a program that is gone. They are usually "
                 L"left over from software you uninstalled or need a reinstall.",
                 {L"On the Services page here, note each service's name and program path to see which software it belongs to.",
                  L"If you still use that software, repair or reinstall it (Settings > Apps > the app > Modify or Repair).",
                  L"If you no longer use it, uninstall it from Settings > Apps.",
                  L"If a service of uninstalled software is still there, open Services (Win+R, services.msc), double-click it and set "
                  L"Startup type to Manual. Do not change Microsoft services or ones you do not recognise."},
                 L"Fewer errors in the logs and less wasted work at startup."});

    t.push_back({L"core-services",
                 {{L"services.core-disabled"}},
                 {},
                 D::Moderate,
                 L"Turn Windows core services back on",
                 L"A Windows service that other features depend on is disabled.",
                 {L"Open Services (Win+R, services.msc), double-click the service named on the Services page.",
                  L"Set Startup type back to its default (usually Automatic or Manual), then Apply and Start.",
                  L"Skip this if you disabled it on purpose and know why."},
                 L"Windows features that depend on the service work again."});

    t.push_back({L"device-drivers",
                 {{L"devices.no-driver"}, {L"devices.problem-code"}},
                 {},
                 D::Easy,
                 L"Fix devices without a working driver",
                 L"Device Manager shows devices with no driver or an error code, so they may not work.",
                 {L"Open Device Manager (Win+X > Device Manager) and find the devices named here (they have a warning sign).",
                  L"Right-click > Update driver, or install the driver from the device or PC maker.",
                  L"If it is a virtual device of software you removed (an emulator or a virtual gamepad, for example), right-click > "
                  L"Uninstall device instead."},
                 L"Every device works, and no half-installed devices are left."});

    t.push_back({L"unsigned-drivers",
                 {{L"devices.driver-unsigned"}},
                 {},
                 D::Moderate,
                 L"Review the drivers that are not signed",
                 L"Windows reports these drivers as not digitally signed, so it cannot confirm who made them or that they are "
                 L"unchanged.",
                 {L"Check that each driver belongs to software you installed on purpose (emulators, virtual devices and modding tools "
                  L"often install such drivers).",
                  L"If you use it, look for a newer, signed version from its maker.",
                  L"If you do not recognise it or no longer need it, uninstall the software from Settings > Apps, or in Device Manager "
                  L"right-click the device > Uninstall device and tick to remove the driver."},
                 L"Only drivers you know and trust run with full access to Windows."});

    t.push_back({L"update-drivers",
                 {{L"devices.driver-age"}, {L"gpu.driver-age"}},
                 {},
                 D::Easy,
                 L"Update old drivers",
                 L"Some drivers are several years old. Newer ones fix bugs and improve compatibility.",
                 {L"For the graphics card, use its maker's app or driver download page.",
                  L"For chipset, network and audio drivers, use the motherboard or PC maker's support page for your model.",
                  L"Restart after installing."},
                 L"Fewer driver bugs and better support for new software and games."});

    t.push_back({L"gpu-resets",
                 {{L"stability.gpu-resets"}},
                 {},
                 D::Moderate,
                 L"Stop the graphics driver from resetting",
                 L"The graphics driver stopped responding and Windows restarted it (a black screen or a flicker, sometimes a crash).",
                 {L"Install the current driver from the graphics card maker (choose a clean installation if offered).",
                  L"Remove any GPU overclock or undervolt.",
                  L"Check temperatures and clean dust from the card.",
                  L"Make sure the card's power cables are fully plugged in."},
                 L"No more black screens or game crashes from the graphics driver."});

    t.push_back({L"app-crashes",
                 {{L"stability.app-crashes"}, {L"stability.app-hangs"}, {L"stability.reliability-index"}},
                 {},
                 D::Easy,
                 L"Fix the programs that crash",
                 L"Programs crashed or stopped responding often.",
                 {L"Open Reliability Monitor (Start, type reliability) to see which programs crash and when.",
                  L"Update or reinstall the programs that appear most.",
                  L"If many different programs crash, look at the stability, memory and heat findings first."},
                 L"Programs that stay open and keep your work."});

    t.push_back({L"bios-update",
                 {{L"config.bios-age", kOnInfo | kOnProblems}},
                 {L"system.machine", L"system.firmware"},
                 D::Advanced,
                 L"Consider a BIOS / UEFI update",
                 L"The motherboard firmware is several years old. Updates fix bugs, security issues and memory compatibility, but a "
                 L"failed update can leave the board unable to start.",
                 {L"Note the exact motherboard model and its revision (printed on the board; the System page shows the model).",
                  L"On the board maker's support page for that model, read what each newer version fixes. Update only if it fixes "
                  L"something you need (stability, memory compatibility, security).",
                  L"Follow the maker's instructions exactly, from a USB stick with the board's own flash tool.",
                  L"Do not switch off during the update. Afterwards the BIOS settings are reset: set the memory profile and boot "
                  L"options again."},
                 L"Fixes from the board maker, sometimes better memory compatibility and security."});

    t.push_back({L"power-plan",
                 {{L"config.power-plan"}, {L"power.cpu-max-state"}},
                 {},
                 D::Easy,
                 L"Let the processor run at full speed",
                 L"The power settings limit the processor below its full speed.",
                 {L"Open Settings > System > Power (or Control Panel > Power Options) and choose Balanced or Best performance.",
                  L"In Change plan settings > Advanced, set Processor power management > Maximum processor state to 100 %."},
                 L"The processor can reach its full speed when you need it."});

    t.push_back({L"startup-programs",
                 {{L"config.startup-programs"}},
                 {},
                 D::Easy,
                 L"Trim the programs that start with Windows",
                 L"Many programs start with Windows, which slows startup and uses memory in the background.",
                 {L"Open Task Manager (Ctrl+Shift+Esc) > Startup apps.",
                  L"Disable programs you do not need right after signing in (they still work when you open them)."},
                 L"Faster startup and more free memory."});

    t.push_back({L"display-refresh",
                 {{L"config.display-refresh"}},
                 {},
                 D::Easy,
                 L"Use the display's full refresh rate",
                 L"A display runs below the highest refresh rate it supports.",
                 {L"Open Settings > System > Display > Advanced display and pick the highest refresh rate.",
                  L"If it is not offered, use a DisplayPort cable or an HDMI cable that supports the rate."},
                 L"Smoother motion on screen."});

    t.push_back({L"graphics-settings",
                 {{L"config.graphics-settings"}},
                 {},
                 D::Easy,
                 L"Review the graphics settings",
                 L"A Windows graphics or visual setting is not at the recommended value.",
                 {L"Open Settings > System > Display > Graphics and Settings > Gaming > Game Mode and compare with the finding."},
                 L"Windows uses the graphics card as intended."});

    t.push_back({L"pcie-link",
                 {{L"config.nvme-link"}, {L"gpu.pcie-link-width"}},
                 {},
                 D::Advanced,
                 L"Check which slot the card or SSD uses",
                 L"A graphics card or NVMe SSD runs on fewer PCIe lanes or a slower link than it supports.",
                 {L"In the motherboard manual, check which slots share lanes (some M.2 slots take lanes from a PCIe slot).",
                  L"Shut down, unplug, and move the card to the main x16 slot or the SSD to a CPU-connected M.2 slot.",
                  L"Make sure the card is fully seated and its bracket screwed in."},
                 L"The card or SSD gets its full bandwidth."});

    t.push_back({L"network",
                 {{L"network.error-counters"}, {L"network.driver-resets"}, {L"network.wifi-signal"}, {L"network.config"},
                  {L"devices.network-link"}},
                 {},
                 D::Moderate,
                 L"Make the network connection reliable",
                 L"A network adapter shows errors, resets, a weak signal or a setting that slows it down.",
                 {L"For cable: replace the network cable and try another port on the router.",
                  L"For Wi-Fi: move closer to the router or remove obstacles, and use the 5 GHz band when available.",
                  L"Install the current network driver from the PC or motherboard maker."},
                 L"Fewer dropouts and steadier speed."});

    t.push_back({L"battery",
                 {{L"battery.wear"}, {L"battery.cycle-count"}},
                 {},
                 D::Easy,
                 L"Look after the battery",
                 L"The battery holds clearly less charge than when new or reports a power issue.",
                 {L"Use the PC maker's battery care setting (charge limit) if it has one.",
                  L"Plan a battery replacement through the PC maker if run time no longer fits your use."},
                 L"Longer run time and no sudden shutdowns on battery."});

    t.push_back({L"fresh-start",
                 {{L"lifetime.fast-startup-uptime", kOnInfo}},
                 {L"power.fast-startup"},
                 D::Easy,
                 L"Use Restart when you want a fresh start",
                 L"Fast Startup is on, so Shut down keeps the Windows kernel and drivers in hibernation and the uptime keeps "
                 L"counting.",
                 {L"Use Start > Power > Restart after updates, driver installs or when something misbehaves.",
                  L"Optional: turn Fast Startup off in Control Panel > Power Options > Choose what the power buttons do."},
                 L"Driver and system glitches are cleared by a real fresh start."});

    t.push_back({L"run-as-administrator",
                 {{kNeedsAdminRule, kOnUnavailable}},
                 {},
                 D::Easy,
                 L"Run the check as administrator",
                 L"Some checks need administrator rights and could not read their data.",
                 {L"Choose Tools > Restart as Administrator and accept the Windows prompt.",
                  L"Click Start Diagnosis again. Nothing is changed on the PC; administrator rights only allow reading more data."},
                 L"Checks that were skipped, such as drive health, are done."});

    return t;
}

constexpr std::uint8_t maskOf(Status s) {
    switch (s) {
        case Status::Info: return kOnInfo;
        case Status::Unavailable: return kOnUnavailable;
        case Status::Possible: return kOnPossible;
        case Status::Confirmed: return kOnConfirmed;
        case Status::Ok: return 0;
    }
    return 0;
}

bool triggers(const Trigger& t, const Finding& f, bool elevated) {
    if ((t.statuses & maskOf(f.status)) == 0) return false;
    if (t.ruleId == kNeedsAdminRule) return !elevated && needsAdministrator(f);
    return f.ruleId == t.ruleId;
}

std::wstring evidenceLine(const Finding& f) {
    if (f.subject.empty() || f.title.find(f.subject) != std::wstring::npos) return f.title;
    return f.subject + L": " + f.title;
}

// Info ranks below Unavailable here: a note is the weakest reason for a tip.
int tipRank(Status s) {
    switch (s) {
        case Status::Confirmed: return 4;
        case Status::Possible: return 3;
        case Status::Unavailable: return 2;
        case Status::Info: return 1;
        case Status::Ok: return 0;
    }
    return 0;
}

}  // namespace

std::wstring_view difficultyWord(Difficulty d) {
    switch (d) {
        case Difficulty::Easy: return L"Easy";
        case Difficulty::Moderate: return L"Moderate";
        case Difficulty::Advanced: return L"Advanced (some risk)";
    }
    return L"";
}

const std::vector<TipRule>& tipRules() {
    static const std::vector<TipRule> table = buildTable();
    return table;
}

const std::vector<NoTip>& rulesWithoutTip() {
    static const std::vector<NoTip> list = {
        {L"system.os", L"a description of the PC"},
        {L"system.uptime", L"a description of the PC"},
        {L"system.machine", L"a description of the PC (quoted by the BIOS tip)"},
        {L"system.firmware", L"a description of the PC (quoted by the BIOS tip)"},
        {L"system.tpm", L"adding a TPM is a hardware or firmware change, not a tip"},
        {L"system.cpu", L"a description of the PC"},
        {L"system.memory", L"a description of the PC"},
        {L"cpu.virtualization", L"a description of the PC"},
        {L"memory.channels", L"a description of the PC"},
        {L"memory.mixed-modules", L"a note; mixed modules usually work, and instability has its own tips"},
        {L"memory.hardware-reserved", L"a note; reserved memory is set by the hardware or firmware"},
        {L"cpu.acpi-thermal-zone", L"a description of the firmware's sensors"},
        {L"battery.present", L"a description of the PC"},
        {L"power.fast-startup", L"a setting, not a problem (quoted by the fresh-start tip)"},
        {L"coverage.collector", L"listed under Couldn't check on the Health summary"},
        {L"storage.health-data", L"listed under Couldn't check; the administrator tip covers it"},
        {L"devices.overall", L"a roll-up of the device findings that have their own tips"},
        {L"services.overall", L"a roll-up of the service findings that have their own tips"},
        {L"network.overall", L"a roll-up of the network findings that have their own tip"},
        {L"lifetime.history", L"a description of the PC"},
    };
    return list;
}

std::vector<Tip> recommendations(const Report& report) {
    std::vector<std::pair<std::size_t, Tip>> found;  // Table position, tip.
    const auto& table = tipRules();
    for (std::size_t r = 0; r < table.size(); ++r) {
        const TipRule& rule = table[r];
        Tip tip;
        for (std::size_t i = 0; i < report.findings.size(); ++i) {
            const Finding& f = report.findings[i];
            const bool hit = std::any_of(rule.triggers.begin(), rule.triggers.end(),
                                         [&](const Trigger& t) { return triggers(t, f, report.elevated); });
            if (!hit) continue;
            tip.findings.push_back(i);
            tip.evidence.push_back(evidenceLine(f));
            if (tip.findings.size() == 1 || tipRank(f.status) > tipRank(tip.worst)) tip.worst = f.status;
        }
        if (tip.findings.empty()) continue;
        for (std::wstring_view id : rule.context)
            for (const Finding& f : report.findings)
                if (f.ruleId == id) tip.evidence.push_back(evidenceLine(f));
        tip.id = rule.id;
        tip.title = rule.title;
        tip.lead = rule.lead;
        tip.benefit = rule.benefit;
        tip.difficulty = rule.difficulty;
        for (std::wstring_view s : rule.steps) tip.steps.emplace_back(s);
        found.emplace_back(r, std::move(tip));
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return tipRank(a.second.worst) > tipRank(b.second.worst);
    });
    std::vector<Tip> out;
    out.reserve(found.size());
    for (auto& [r, tip] : found) out.push_back(std::move(tip));
    return out;
}

std::wstring tipWhy(const Tip& tip) {
    std::wstring out = tip.lead;
    const std::size_t n = std::min(tip.evidence.size(), kMaxTipEvidence);
    for (std::size_t i = 0; i < n; ++i) out += L"\r\n\u2022 " + tip.evidence[i];
    if (tip.evidence.size() > n) out += L"\r\n\u2022 and " + std::to_wstring(tip.evidence.size() - n) + L" more";
    return out;
}

std::wstring describeTip(const Tip& tip) {
    std::wstring out = tip.title + L"\r\n\r\nWhy this is suggested:\r\n" + tipWhy(tip) + L"\r\n\r\nHow to do it yourself:";
    for (std::size_t i = 0; i < tip.steps.size(); ++i) out += L"\r\n" + std::to_wstring(i + 1) + L". " + tip.steps[i];
    out += L"\r\n\r\nWhat you gain: " + tip.benefit;
    out += L"\r\nDifficulty and risk: " + std::wstring(difficultyWord(tip.difficulty));
    out += L"\r\n\r\nThis app does not change anything; the steps are yours to take or skip.";
    return out;
}

Sheet tipsSheet(const Report& report, const std::vector<Tip>& tips) {
    Sheet sheet;
    sheet.hint = L"Suggestions only: this app never changes anything on your PC. Select a tip to see why it is suggested and the "
                 L"steps to do it yourself. Double-click it (or press Enter) to open the page with the evidence.";
    SheetSection banner{L"Before you start",
                        L"Every tip is shown only because a finding in this check-up points to it. The app never applies them.", {}};
    banner.rows.push_back({L"Suggestions only", L"This app never changes anything on your PC. Each tip says why it is shown and how to do it yourself.",
                           L"", Status::Info,
                           L"Nothing here is done automatically. Read a tip's steps, decide whether it fits you, and skip anything "
                           L"you are not comfortable with. Advanced tips carry some risk; the details say which.",
                           std::nullopt});
    sheet.sections.push_back(std::move(banner));

    SheetSection list{L"Suggested for this PC",
                      L"Most important first: tips for problems, then for possible problems, then for notes. The Difficulty column says "
                      L"how hard and how risky each one is.",
                      {}};
    for (const Tip& tip : tips) {
        const Finding& first = report.findings[tip.findings.front()];
        list.rows.push_back({tip.title, tip.lead, std::wstring(difficultyWord(tip.difficulty)), tip.worst, describeTip(tip),
                             targetFor(first)});
    }
    if (tips.empty()) {
        const bool checked = !report.findings.empty();
        list.rows.push_back({checked ? L"Nothing to suggest" : L"Not checked yet",
                             checked ? L"No finding in this check-up calls for a tip." : L"Click Start Diagnosis first.", L"",
                             checked ? std::optional<Status>(Status::Ok) : std::nullopt,
                             checked ? L"No finding matched a tip. The detailed pages still list every result."
                                     : L"Tips are picked from the findings of a check-up.",
                             std::nullopt});
    }
    sheet.sections.push_back(std::move(list));
    return sheet;
}

}  // namespace pchc::guide

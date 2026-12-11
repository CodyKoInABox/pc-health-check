#include "core/guide/plain_text.h"

#include <array>
#include <utility>

namespace pchc::guide {
namespace {

// One line per rule id. Headlines name the kind of issue in everyday words and carry no numbers:
// the finding's own title (shown next to it) has the values.
constexpr std::pair<std::wstring_view, PlainText> kTexts[] = {
    {L"battery.present", {L"Battery", L"Whether this PC has a battery."}},
    {L"battery.cycle-count", {L"The battery has been charged many times", L"Batteries hold less charge as they age, so it may run out sooner."}},
    {L"battery.wear", {L"The battery has worn down", L"A worn battery holds noticeably less charge than when it was new."}},
    {L"battery.power", {L"Battery", L"Battery state."}},
    {L"power.cpu-max-state", {L"Windows is capping the processor's speed", L"A cap below 100 % makes the PC slower than it can be."}},
    {L"power.fast-startup", {L"Fast Startup is on", L"With it, Shut down does not fully restart Windows, so some fixes only apply after Restart."}},
    {L"os.sfc-result", {L"Windows found damaged system files", L"Damaged system files can cause crashes and strange errors."}},
    {L"os.update-service", {L"Windows Update is turned off", L"Without it, security fixes do not get installed."}},
    {L"os.update-age", {L"Windows has not installed updates in a long time", L"Missing updates leave known security holes open."}},
    {L"os.activation", {L"Windows is not activated", L"Some settings stay locked and Windows keeps reminding you."}},
    {L"security.antivirus", {L"No antivirus protection is active", L"Without it the PC is exposed to malware."}},
    {L"security.defender-signatures", {L"The virus definitions are out of date", L"New threats may not be recognised."}},
    {L"security.uac", {L"User Account Control is off", L"Programs can change system settings without asking you."}},
    {L"security.smb1", {L"An old, insecure file-sharing protocol (SMBv1) is on", L"SMBv1 has been used by well-known ransomware and is rarely needed."}},
    {L"security.memory-integrity", {L"Memory integrity (Core isolation) is off", L"It blocks some attacks that go through drivers."}},
    {L"security.bitlocker", {L"The Windows drive is not encrypted", L"If the PC is lost or stolen, its files can be read."}},
    {L"security.defender", {L"Microsoft Defender's real-time protection is off", L"Files are not scanned as they arrive."}},
    {L"security.firewall", {L"The Windows firewall is off", L"The PC is more exposed to other devices on the network."}},
    {L"security.secure-boot", {L"Secure Boot is off", L"It helps block malware that starts before Windows."}},
    {L"config.startup-programs", {L"Many programs start with Windows", L"They slow down startup and use memory in the background."}},
    {L"config.display-refresh", {L"The monitor is not using its best refresh rate", L"Motion looks less smooth than the monitor can show."}},
    {L"config.graphics-settings", {L"Graphics settings", L"Game Mode, GPU scheduling and visual effects."}},
    {L"config.nvme-link", {L"An SSD is connected at reduced speed", L"The drive cannot reach its full speed in this slot or setting."}},
    {L"config.power-plan", {L"The power plan holds the PC back", L"A power-saving plan on a desktop makes it slower than it can be."}},
    {L"config.bios-age", {L"The BIOS (firmware) is old", L"Firmware updates can fix stability, compatibility and security problems."}},
    {L"coverage.collector", {L"A check did not finish", L"Its part of the PC was not fully checked."}},
    {L"active.cpu.computation", {L"The processor made calculation errors under load", L"This points to instability: overheating, overclocking or failing hardware."}},
    {L"active.cpu.clock", {L"The processor slowed down under sustained load", L"It may be overheating or held back by power limits."}},
    {L"active.cpu.temperature", {L"The processor got very hot during the load test", L"Heat slows the PC down and shortens hardware life."}},
    {L"active.memory.patterns", {L"The memory test found errors", L"Faulty memory corrupts data and causes crashes."}},
    {L"active.disk.read-speed", {L"A drive reads slower than drives of its kind", L"It may be on a slow port or cable, or starting to fail."}},
    {L"devices.problem-code", {L"A device is not working properly", L"Windows reports a problem with it, so it may not work."}},
    {L"devices.no-driver", {L"A device has no driver", L"Without a driver the device cannot work."}},
    {L"devices.driver-age", {L"Some drivers are very old", L"Old drivers can miss stability and performance fixes."}},
    {L"devices.driver-unsigned", {L"Some drivers are not digitally signed", L"Windows cannot confirm who made them; keep them only if you trust the software that installed them."}},
    {L"devices.network-link", {L"The wired network connection is slower than it could be", L"A bad cable or port can limit speed."}},
    {L"devices.overall", {L"Devices", L"Devices without problems."}},
    {L"services.auto-stopped", {L"A program's background service failed to start", L"The program that needs it may not work, and it adds errors at every start."}},
    {L"services.crash-events", {L"A background service keeps failing", L"Repeated failures usually mean broken or leftover software."}},
    {L"services.core-disabled", {L"An important Windows service is turned off", L"Windows features that depend on it will not work."}},
    {L"services.missing-binary", {L"A background service points to a program that is gone", L"It is usually left behind by uninstalled software and only causes errors."}},
    {L"services.overall", {L"Services", L"Services without problems."}},
    {L"memory.commit", {L"The PC is running out of memory", L"When memory runs out, programs slow down or close."}},
    {L"memory.commit-peak", {L"The PC ran out of memory at some point", L"When that happens programs can freeze, crash or refuse to open."}},
    {L"memory.no-pagefile", {L"Windows has no page file", L"Programs run out of memory sooner, and Windows cannot save a crash dump after a blue screen."}},
    {L"memory.pagefile-small", {L"The page file is set very small", L"Programs can run out of memory early, and a crash dump may not fit."}},
    {L"memory.mixed-modules", {L"The memory modules are not identical", L"Mixed modules usually work but run at the settings they all support."}},
    {L"memory.hardware-reserved", {L"Some memory is reserved by hardware", L"Windows cannot use memory set aside for integrated graphics or the firmware."}},
    {L"memory.speed-below-rated", {L"The memory runs slower than it is rated for", L"The PC may be leaving performance on the table."}},
    {L"memory.xmp-speed", {L"The memory is not running at its advertised speed", L"The kit's faster profile (XMP) is probably turned off in the BIOS."}},
    {L"memory.diagnostic-errors", {L"The Windows memory test found errors", L"Faulty memory corrupts data and causes crashes."}},
    {L"cpu.thermal-throttling", {L"The processor slowed down because of heat", L"Overheating makes the PC slower and stresses the hardware."}},
    {L"cpu.temperature", {L"Processor temperature", L"How hot the processor runs."}},
    {L"cpu.acpi-thermal-zone", {L"Firmware temperature sensors", L"What the firmware's own thermal zones report; not always the processor itself."}},
    {L"gpu.pcie-link-width", {L"The graphics card runs on fewer lanes than it can", L"It may be in the wrong slot or not fully seated, which costs performance."}},
    {L"gpu.temperature", {L"The graphics card runs hot", L"Heat slows the card down and shortens its life."}},
    {L"gpu.throttling", {L"The graphics card is slowing itself down", L"Heat or power limits are costing performance."}},
    {L"gpu.ecc-errors", {L"The graphics card's memory reported errors", L"Memory errors on the card can cause crashes or visual glitches."}},
    {L"gpu.driver-age", {L"The graphics driver is old", L"Newer drivers fix bugs and improve performance in new games and apps."}},
    {L"stability.whea", {L"The hardware reported serious errors", L"They come from the processor, memory or motherboard and can cause crashes."}},
    {L"stability.whea-corrected", {L"The hardware had to correct errors", L"Occasional ones are harmless; many can be an early warning of failing hardware."}},
    {L"stability.bugchecks", {L"Windows crashed with a blue screen", L"Blue screens lose unsaved work and point to driver or hardware trouble."}},
    {L"stability.unexpected-shutdowns", {L"The PC switched off without shutting down properly", L"Sudden power-offs lose work and can damage files. Common causes are a power outage, a held power button or forced reset, a freeze or crash, or power supply or overheating problems; Windows cannot tell which."}},
    {L"stability.disk-errors", {L"Windows logged errors reading or writing a drive", L"This can mean a failing drive or a bad cable, and puts files at risk."}},
    {L"stability.filesystem-corruption", {L"Windows found damage in a drive's file system", L"Damaged file systems can lose files."}},
    {L"stability.gpu-resets", {L"The graphics driver stopped and restarted", L"The screen freezes or goes black for a moment; it points to driver, heat or power trouble."}},
    {L"stability.app-crashes", {L"Programs crashed", L"Frequent crashes of the same program point to a problem with that program."}},
    {L"stability.app-hangs", {L"Programs stopped responding", L"Frequent hangs can come from a busy or struggling PC, or from the program itself."}},
    {L"stability.reliability-index", {L"Windows rates the PC's reliability low", L"Windows' own score drops after crashes and failed updates."}},
    {L"stability.correlation.disk-errors-and-drive-damage", {L"A drive is failing", L"Both Windows and the drive itself report damage, so files on it are at risk."}},
    {L"network.error-counters", {L"A network adapter is losing data", L"Errors cause slow or dropped connections."}},
    {L"network.driver-resets", {L"A network adapter keeps resetting", L"The connection drops for a moment each time."}},
    {L"network.wifi-signal", {L"The Wi-Fi signal is weak or slow", L"A weak signal means slow, unstable internet."}},
    {L"network.config", {L"Network settings", L"How the connected adapters are set up."}},
    {L"network.overall", {L"Network", L"Network adapters without problems."}},
    {L"os.pending-reboot", {L"Windows is waiting for a restart", L"Updates or changes are not finished until the PC restarts."}},
    {L"os.component-store", {L"Windows' repair store is damaged", L"Windows may fail to install updates or repair itself."}},
    {L"storage.smart.overall", {L"A drive says it is failing", L"The drive's own self-check reports failure; files on it are at risk."}},
    {L"storage.nvme.critical-warning", {L"An SSD raised a critical warning", L"The drive itself says something is wrong (heat, wear or errors)."}},
    {L"storage.nvme.percentage-used", {L"An SSD is wearing out", L"SSDs can only be written so much, and this one is near its rated limit."}},
    {L"storage.nvme.available-spare", {L"An SSD is running out of spare space", L"It uses spare blocks to replace worn ones; when they run out it can fail."}},
    {L"storage.nvme.media-errors", {L"An SSD reported data errors", L"Data it stores may be damaged."}},
    {L"storage.ata.reallocated-sectors", {L"A drive has replaced damaged areas", L"It is a sign of wear or damage, and more may follow."}},
    {L"storage.ata.reported-uncorrectable", {L"A drive could not read some data", L"Files in those places may be damaged."}},
    {L"storage.ata.pending-sectors", {L"A drive has unstable areas", L"Data in those places may become unreadable."}},
    {L"storage.ata.offline-uncorrectable", {L"A drive has unreadable areas", L"Files in those places may be damaged."}},
    {L"storage.ata.crc-errors", {L"There are data errors on a drive's cable", L"Usually a loose or bad SATA cable; it slows the drive and can cause errors."}},
    {L"storage.ata.failing-attributes", {L"A drive reports failing health values", L"The drive's own health data has crossed its maker's warning limit."}},
    {L"storage.ata.ssd-life", {L"An SSD is near the end of its rated life", L"Worn SSDs become slow or stop accepting writes."}},
    {L"storage.temperature", {L"A drive runs hot", L"Heat shortens a drive's life and can slow it down."}},
    {L"storage.health-data", {L"A drive's health could not be read", L"Without it nothing can be said about wear or damage."}},
    {L"storage.volume.free-space", {L"A drive is almost full", L"Full drives slow Windows down and make updates fail."}},
    {L"lifetime.history", {L"Power-on history", L"How long Windows has been running, from its event log."}},
    {L"lifetime.fast-startup-uptime", {L"Uptime only restarts after Restart", L"With Fast Startup, Shut down keeps the same Windows session."}},
};

}  // namespace

std::optional<PlainText> plainTextFor(std::wstring_view ruleId) {
    for (const auto& [id, text] : kTexts)
        if (id == ruleId) return text;
    return std::nullopt;
}

std::wstring_view statusWord(Status s) {
    switch (s) {
        case Status::Confirmed: return L"Problem";
        case Status::Possible: return L"Possible problem";
        case Status::Unavailable: return L"Couldn't check";
        case Status::Ok: return L"Good";
        case Status::Info: return L"Note";
    }
    return L"Note";
}

std::wstring_view statusMeaning(Status s) {
    switch (s) {
        case Status::Confirmed:
            return L"Problem: the PC, Windows or the part itself reported it, or two separate sources agree. Worth fixing.";
        case Status::Possible:
            return L"Possible problem: the evidence points that way but does not prove it. Worth a look.";
        case Status::Unavailable:
            return L"Couldn't check: the data could not be read (often it needs administrator rights). Nothing is claimed either way.";
        case Status::Ok:
            return L"Good: checked, and the evidence says it is healthy right now.";
        case Status::Info:
            return L"Note: a plain fact with no verdict, such as the BIOS date.";
    }
    return L"";
}

}  // namespace pchc::guide

#include "core/devices/problem_codes.h"


namespace pchc::devices {
namespace {

struct Row {
    std::uint32_t code;
    Status status;
    const wchar_t* name;
    const wchar_t* explanation;
    const wchar_t* advice;
};

constexpr Status C = Status::Confirmed;
constexpr Status P = Status::Possible;
constexpr Status I = Status::Info;

constexpr const wchar_t* kDriverAdvice =
    L"Install the latest driver from the device or PC maker (Device Manager > Update driver), or reinstall it.";

// Source: Microsoft, "Device Manager Error Codes" (code, message) and cfg.h CM_PROB_*.
constexpr Row kRows[] = {
    {1, C, L"The device is not configured correctly",
     L"Windows could not finish configuring the device, so it is not working.", kDriverAdvice},
    {3, P, L"The driver may be corrupted, or the system is low on memory",
     L"Windows could not load the driver, most often because the driver files are damaged or memory ran out.",
     L"Restart the PC; if it persists, reinstall the driver."},
    {9, P, L"Windows cannot identify the hardware",
     L"The hardware reported an invalid ID, which usually means a fault in the hardware or its firmware.",
     L"Check for a BIOS/firmware update, and contact the maker if it persists."},
    {10, C, L"The device cannot start",
     L"Windows loaded the driver but the device did not start, so it is not working.", kDriverAdvice},
    {12, C, L"Not enough free resources for the device",
     L"Two devices want the same system resources and Windows could not give this one what it needs.",
     L"Check the BIOS/firmware settings and remove or disable other devices that may share its resources."},
    {14, P, L"The device cannot work until the PC is restarted",
     L"A change (often a driver install or update) has not taken effect yet.", L"Restart the PC."},
    {16, P, L"Windows cannot identify all the resources the device uses",
     L"The device's resource list is incomplete.", L"Check for a BIOS/firmware update; update the driver."},
    {18, C, L"The drivers for the device need to be reinstalled",
     L"Windows found the driver unusable and wants it installed again.", kDriverAdvice},
    {19, C, L"The device's configuration is incomplete or damaged",
     L"The registry information Windows keeps for this device is missing or damaged.",
     L"Reinstall the driver. If it persists, uninstall the device in Device Manager and restart."},
    {21, I, L"Windows is removing the device",
     L"The device is in the middle of being removed. This is normally short.",
     L"Wait a moment, or restart the PC if it does not go away."},
    {22, I, L"The device is disabled",
     L"The device was turned off (usually by a user or program), so Windows is not using it. This is a setting, "
     L"not a fault.",
     L"If you want to use it, right-click it in Device Manager and choose Enable device."},
    {24, P, L"The device is not present, not working properly, or lacks drivers",
     L"Windows lists the device but cannot talk to it, or its drivers are incomplete.", kDriverAdvice},
    {28, P, L"No driver is installed for the device",
     L"Windows found hardware but has no driver for it, so the hardware cannot be used.", kDriverAdvice},
    {29, I, L"The device is disabled by the firmware",
     L"The BIOS/UEFI did not give the device any resources, which is how firmware turns a device off.",
     L"If you want to use it, enable it in the BIOS/UEFI settings."},
    {30, C, L"The device shares an interrupt that cannot be shared",
     L"Another device is using the same interrupt line and Windows could not resolve the conflict.",
     L"Check the BIOS/firmware settings and update drivers."},
    {31, C, L"Windows cannot load the drivers for the device",
     L"The device is not working properly because Windows cannot load its drivers.", kDriverAdvice},
    {32, P, L"The driver (service) for the device is disabled",
     L"The driver's startup type is set to Disabled, or another driver is meant to take its place.",
     L"Reinstall the driver; the startup type is a Windows setting this tool never changes."},
    {33, P, L"Windows cannot determine which resources the device needs",
     L"A resource translation failed.", L"Check for a BIOS/firmware update; update the driver."},
    {34, P, L"Windows cannot determine the device's settings",
     L"The device needs manual configuration, which is rare on modern hardware.",
     L"Check the device's documentation or update its driver."},
    {35, P, L"The firmware does not give Windows enough information to set the device up",
     L"The BIOS/UEFI tables for this device are incomplete.", L"Check for a BIOS/firmware update."},
    {36, P, L"The device asks for an interrupt that is not available",
     L"An interrupt translation failed (PCI interrupt settings in the BIOS may be wrong).",
     L"Check the BIOS/firmware settings or update it."},
    {37, C, L"The driver failed when it started",
     L"Windows loaded the driver, but it reported an error while initializing, so the device is not working.",
     kDriverAdvice},
    {38, P, L"The driver cannot load because an earlier copy is still in memory",
     L"A previous instance of the driver has not been unloaded yet.", L"Restart the PC."},
    {39, C, L"The driver is missing, damaged or incompatible",
     L"Windows could not load the driver because it, or something it needs, is corrupted or missing.", kDriverAdvice},
    {40, C, L"The driver's registry information is missing or wrong",
     L"Windows cannot read the service entry that tells it how to start the driver.", kDriverAdvice},
    {41, P, L"The driver loaded but the hardware was not found",
     L"Windows loaded the driver, but could not find the device it is meant for.",
     L"Check that the hardware is connected and enabled; reinstall the driver."},
    {42, P, L"A duplicate of this device is already running",
     L"Windows found two devices with the same identity.", L"Restart the PC; if it persists, uninstall the duplicate."},
    {43, C, L"Windows stopped the device because it reported problems",
     L"The device or its driver told Windows that something failed, so Windows turned it off.",
     L"Restart the PC, update the driver, and check the device's power and connection. If it keeps happening, "
     L"the hardware may be failing."},
    {44, P, L"A program or service shut the device down",
     L"An application or service asked Windows to stop this device.", L"Restart the PC."},
    {45, I, L"The device is not connected",
     L"Windows remembers the device but it is not plugged in right now.", L"Reconnect the device if you need it."},
    {46, I, L"The device is not available because Windows is shutting down",
     L"This appears only while the system is shutting down.", L"Nothing to do."},
    {47, I, L"The device is ready to be removed",
     L"It was prepared for safe removal and has not been unplugged yet.", L"Unplug it or plug it in again."},
    {48, C, L"Windows blocked the driver because of known problems",
     L"The software for this device is known to cause crashes or other problems, so Windows will not start it.",
     L"Install an updated driver from the device or PC maker."},
    {49, C, L"Windows cannot start new devices: the registry is too large",
     L"The system's registry hive has reached its size limit.",
     L"Uninstall devices you no longer use; if it persists, a Windows repair may be needed."},
    {50, P, L"Windows cannot apply all the device's properties",
     L"Some settings for the device could not be saved.", L"Reinstall the driver."},
    {51, P, L"The device is waiting for another device to start",
     L"It depends on a device that has not started.", L"Restart the PC and check the other device."},
    {52, C, L"Windows cannot verify the driver's digital signature",
     L"Windows only starts drivers whose publisher it can verify; this one failed that check or is unsigned.",
     L"Install a signed driver from the device or PC maker."},
    {53, I, L"The device is reserved for the Windows kernel debugger",
     L"A debugging setup has reserved this device.", L"Nothing to do unless you did not set up debugging."},
    {54, P, L"The device is failing or being reset",
     L"The firmware (ACPI) reports the device is resetting; this can be brief or can mean a fault.",
     L"Restart the PC; if it persists, check for BIOS/firmware and driver updates."},
};

}  // namespace

ProblemInfo describeProblem(std::uint32_t code) {
    ProblemInfo p;
    p.code = code;
    if (code == 0) {
        p.name = L"No problem reported";
        return p;
    }
    for (const Row& r : kRows) {
        if (r.code != code) continue;
        p.status = r.status;
        p.kind = code == 28 ? ProblemKind::NoDriver : ProblemKind::Other;
        p.name = r.name;
        p.explanation = r.explanation;
        p.advice = r.advice;
        return p;
    }
    p.kind = ProblemKind::Other;
    p.status = Status::Possible;
    p.known = false;
    p.name = L"Windows reports problem code " + std::to_wstring(code);
    p.explanation = L"Device Manager marked this device with an error code that this tool has no description for.";
    p.advice = L"Look the code up in Device Manager (device Properties > General), and check for a driver update.";
    return p;
}

}  // namespace pchc::devices

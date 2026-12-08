#include "collectors/os_security_collector.h"

#include <windows.h>

#include <cwctype>

#include "core/cim.h"
#include "core/os/decode.h"
#include "core/os/os_security_report.h"
#include "core/text.h"
#include "platform/com.h"
#include "platform/os_state.h"
#include "platform/security_com.h"
#include "platform/wmi.h"

namespace pchc {
namespace {

constexpr std::size_t kCbsTailBytes = 16u << 20;  // Recent servicing history only.
constexpr std::int64_t kDayMs = 86'400'000;

std::int64_t nowUnixMs() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t ticks = (std::uint64_t{ft.dwHighDateTime} << 32) | ft.dwLowDateTime;
    return static_cast<std::int64_t>((ticks - 116444736000000000ull) / 10000);
}

std::optional<std::int64_t> asInt(const platform::WmiRow& row, const wchar_t* name) {
    const Value* v = row.find(name);
    if (!v) return std::nullopt;
    if (const auto* i = std::get_if<std::int64_t>(v)) return *i;
    if (const auto* s = std::get_if<std::wstring>(v)) return parseInt64(*s);
    if (const auto* b = std::get_if<bool>(v)) return *b ? 1 : 0;
    return std::nullopt;
}
std::optional<bool> asBool(const platform::WmiRow& row, const wchar_t* name) {
    const Value* v = row.find(name);
    if (const auto* b = v ? std::get_if<bool>(v) : nullptr) return *b;
    return std::nullopt;
}
std::wstring asText(const platform::WmiRow& row, const wchar_t* name) {
    const Value* v = row.find(name);
    if (const auto* s = v ? std::get_if<std::wstring>(v) : nullptr) return *s;
    if (const auto* i = v ? std::get_if<std::int64_t>(v) : nullptr) return std::to_wstring(*i);
    return {};
}

Result<platform::WmiQueryResult> query(const wchar_t* ns, const wchar_t* wql) {
    auto wmi = platform::WmiConnection::connect(ns);
    if (!wmi) return Result<platform::WmiQueryResult>::fail(wmi.error());
    return wmi->query(wql);
}

Result<std::vector<os::AvProduct>> readAntivirus() {
    auto rows = query(L"ROOT\\SecurityCenter2", L"SELECT displayName, productState FROM AntiVirusProduct");
    if (!rows)
        return Result<std::vector<os::AvProduct>>::fail(
            L"Windows Security Center could not be queried (it does not exist on Windows Server): " + rows.error());
    std::vector<os::AvProduct> out;
    for (const auto& r : rows->rows)
        out.push_back({asText(r, L"displayName"), static_cast<std::uint32_t>(asInt(r, L"productState").value_or(0))});
    return out;
}

Result<os::DefenderStatus> readDefender() {
    constexpr const wchar_t* kNs = L"ROOT\\Microsoft\\Windows\\Defender";
    auto rows = query(kNs, L"SELECT AMRunningMode, AntivirusEnabled, RealTimeProtectionEnabled, IsTamperProtected, "
                           L"AntivirusSignatureAge, AntivirusSignatureVersion, QuickScanAge, FullScanAge FROM MSFT_MpComputerStatus");
    if (!rows)  // Older Defender versions lack AMRunningMode / IsTamperProtected.
        rows = query(kNs, L"SELECT AntivirusEnabled, RealTimeProtectionEnabled, AntivirusSignatureAge, "
                          L"AntivirusSignatureVersion, QuickScanAge, FullScanAge FROM MSFT_MpComputerStatus");
    if (!rows) return Result<os::DefenderStatus>::fail(L"Defender status could not be read: " + rows.error());
    if (rows->rows.empty()) return Result<os::DefenderStatus>::fail(L"Defender returned no status");
    const auto& r = rows->rows.front();
    os::DefenderStatus d;
    d.runningMode = asText(r, L"AMRunningMode");
    d.realtime = asBool(r, L"RealTimeProtectionEnabled");
    d.antivirusEnabled = asBool(r, L"AntivirusEnabled");
    d.tamperProtected = asBool(r, L"IsTamperProtected");
    d.signatureAgeDays = asInt(r, L"AntivirusSignatureAge");
    d.signatureVersion = asText(r, L"AntivirusSignatureVersion");
    d.quickScanAgeDays = asInt(r, L"QuickScanAge");
    d.fullScanAgeDays = asInt(r, L"FullScanAge");
    return d;
}

Result<os::DeviceGuardState> readDeviceGuard() {
    auto rows = query(L"ROOT\\Microsoft\\Windows\\DeviceGuard",
                      L"SELECT VirtualizationBasedSecurityStatus, SecurityServicesRunning, SecurityServicesConfigured FROM Win32_DeviceGuard");
    if (!rows) return Result<os::DeviceGuardState>::fail(L"Device Guard status could not be read: " + rows.error());
    if (rows->rows.empty()) return Result<os::DeviceGuardState>::fail(L"Device Guard returned no status");
    const auto& r = rows->rows.front();
    return os::DeviceGuardState{asInt(r, L"VirtualizationBasedSecurityStatus"), asText(r, L"SecurityServicesRunning"),
                                asText(r, L"SecurityServicesConfigured")};
}

Result<std::int64_t> readSmb1() {
    auto rows = query(L"ROOT\\CIMV2", L"SELECT InstallState FROM Win32_OptionalFeature WHERE Name = 'SMB1Protocol'");
    if (!rows) return Result<std::int64_t>::fail(L"Optional features could not be listed: " + rows.error());
    if (rows->rows.empty()) return std::int64_t{3};  // The feature does not exist on this Windows: not present.
    if (const auto s = asInt(rows->rows.front(), L"InstallState")) return *s;
    return Result<std::int64_t>::fail(L"The SMB 1.0 feature has no install state");
}

Result<os::Activation> readActivation() {
    // Windows' own application id; PartialProductKey filters to the installed license.
    auto rows = query(L"ROOT\\CIMV2", L"SELECT Name, LicenseStatus FROM SoftwareLicensingProduct WHERE "
                                      L"ApplicationID = '55c92734-d682-4d71-983e-d6ec3f16059f' AND PartialProductKey IS NOT NULL");
    if (!rows) return Result<os::Activation>::fail(L"Licensing status could not be read: " + rows.error());
    if (rows->rows.empty()) return Result<os::Activation>::fail(L"No installed Windows license was found");
    const auto& r = rows->rows.front();
    return os::Activation{asText(r, L"Name"), asInt(r, L"LicenseStatus").value_or(-1)};
}

Result<os::RestorePoints> readRestorePoints(bool elevated) {
    auto rows = query(L"ROOT\\DEFAULT", L"SELECT CreationTime, Description FROM SystemRestore");
    if (!rows)
        return Result<os::RestorePoints>::fail(L"Restore points could not be listed: " + rows.error() +
                                               (elevated ? L"" : L" (administrator rights are usually required)"));
    os::RestorePoints rp;
    rp.count = static_cast<std::int64_t>(rows->rows.size());
    for (const auto& r : rows->rows) {
        const auto when = parseCimDateTime(asText(r, L"CreationTime"));
        if (when && (!rp.latestMs || when->unixMs > *rp.latestMs)) {
            rp.latestMs = when->unixMs;
            rp.latestDescription = asText(r, L"Description");
        }
    }
    return rp;
}

Result<std::vector<std::int64_t>> readHotfixDays() {
    auto rows = query(L"ROOT\\CIMV2", L"SELECT InstalledOn FROM Win32_QuickFixEngineering");
    if (!rows) return Result<std::vector<std::int64_t>>::fail(rows.error());
    std::vector<std::int64_t> days;
    for (const auto& r : rows->rows)
        if (const auto d = os::parseHotfixDate(asText(r, L"InstalledOn"))) days.push_back(*d);
    return days;
}

Result<std::vector<os::BitLockerVolume>> readBitLockerWmi() {
    auto rows = query(L"ROOT\\CIMV2\\Security\\MicrosoftVolumeEncryption",
                      L"SELECT DriveLetter, ProtectionStatus FROM Win32_EncryptableVolume");
    if (!rows) return Result<std::vector<os::BitLockerVolume>>::fail(rows.error());
    const std::wstring systemDrive = platform::windowsDirectory().substr(0, 2);
    std::vector<os::BitLockerVolume> out;
    for (const auto& r : rows->rows) {
        os::BitLockerVolume v;
        v.drive = asText(r, L"DriveLetter");
        if (v.drive.empty()) continue;
        v.systemDrive = equalsNoCase(v.drive, systemDrive);
        const auto s = asInt(r, L"ProtectionStatus");
        v.status = s ? Result<std::wstring>(os::bitLockerProtectionStatusName(*s)) : Result<std::wstring>::fail(L"No status");
        out.push_back(std::move(v));
    }
    return out;
}

bool hasSuccessfulInstall(const Result<std::vector<os::UpdateHistoryEntry>>& h) {
    if (!h) return false;
    for (const auto& e : *h)
        if (e.operation == 1 && (e.resultCode == 2 || e.resultCode == 3)) return true;
    return false;
}

class OsSecurityCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"os.security", L"Windows integrity and security settings",
                                             Category::Security, Access::PrefersAdmin, Intensity::Passive, 3};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        const platform::ComApartment com;
        os::OsSecurityInputs in;
        in.nowMs = nowUnixMs();
        auto step = [&](const wchar_t* what, double p) {
            ctx.step(what, p);
            return !ctx.cancelled();
        };
        if (!step(L"Checking for a pending restart", 0.0)) return cancel(out);
        in.restart = platform::readPendingRestart();
        in.update.serviceStart = platform::readServiceStartType(L"wuauserv");
        in.uac = platform::readUacValues();

        if (!step(L"Reading the servicing log (CBS.log)", 0.08)) return cancel(out);
        if (auto text = platform::readCbsLogTail(kCbsTailBytes)) in.cbs = os::parseCbsLog(*text);
        else in.cbs = Result<os::CbsLogSummary>::fail(text.error() + (ctx.elevated ? L"" : L" (try running as administrator)"));

        if (!com.ok()) {
            out.outcome = RunOutcome::Partial;
            out.message = L"COM could not be initialized, so only registry and log checks ran.";
            out.components = os::buildOsSecurityComponents(in);
            return;
        }
        if (!step(L"Reading the Windows Update history", 0.2)) return cancel(out);
        in.update.history = platform::readUpdateHistory(500);
        if (!hasSuccessfulInstall(in.update.history)) in.update.hotfixDays = readHotfixDays();

        if (!step(L"Reading antivirus and Defender status", 0.35)) return cancel(out);
        in.antivirus = readAntivirus();
        in.defender = readDefender();
        if (!step(L"Reading firewall and core isolation", 0.5)) return cancel(out);
        in.firewall = platform::readFirewallProfiles();
        in.deviceGuard = readDeviceGuard();
        if (!step(L"Checking SMBv1", 0.6)) return cancel(out);
        in.smb1FeatureState = readSmb1();

        if (!step(L"Reading BitLocker status", 0.7)) return cancel(out);
        if (ctx.elevated) {
            in.bitlocker = readBitLockerWmi();
            in.bitLockerSource = L"BitLocker (Win32_EncryptableVolume)";
        }
        if (!ctx.elevated || !in.bitlocker) {
            const std::wstring wmiError = in.bitlocker ? std::wstring() : in.bitlocker.error();
            in.bitlocker = platform::readBitLockerFromShell();
            in.bitLockerSource = L"Explorer (System.Volume.BitLockerProtection)";
            if (!in.bitlocker && ctx.elevated) in.bitlocker = Result<std::vector<os::BitLockerVolume>>::fail(wmiError + L"; " + in.bitlocker.error());
        }

        if (!step(L"Reading activation and restore points", 0.8)) return cancel(out);
        in.activation = readActivation();
        in.restorePoints = readRestorePoints(ctx.elevated);

        if (!step(L"Measuring temporary folders", 0.92)) return cancel(out);
        in.temp.push_back(platform::measureFolder(L"user", platform::userTempFolder(), 200'000, 1500));
        in.temp.push_back(platform::measureFolder(L"windows", platform::windowsTempFolder(), 200'000, 1500));

        out.components = os::buildOsSecurityComponents(in);
        std::vector<std::wstring> gaps;
        if (!in.cbs) gaps.push_back(L"CBS.log could not be read");
        if (!in.update.history && !(in.update.hotfixDays && !in.update.hotfixDays->empty()))
            gaps.push_back(L"no update history");
        if (!in.antivirus) gaps.push_back(L"no Security Center data");
        if (!in.firewall.publicNetwork) gaps.push_back(L"firewall state unknown");
        if (!gaps.empty()) {
            out.outcome = RunOutcome::Partial;
            std::wstring msg = join(gaps, L"; ");
            msg[0] = static_cast<wchar_t>(towupper(msg[0]));
            out.message = msg + L" (see the Windows & Security tab for the reasons).";
        }
    }

private:
    static void cancel(CollectorOutput& out) { out.outcome = RunOutcome::Cancelled; }
};

}  // namespace

std::unique_ptr<Collector> createOsSecurityCollector() { return std::make_unique<OsSecurityCollector>(); }

}  // namespace pchc

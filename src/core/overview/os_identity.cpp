#include "core/overview/os_identity.h"

#include "core/text.h"

namespace pchc::overview {
namespace {

Result<std::wstring> nonEmpty(const Result<std::wstring>& r, const wchar_t* what) {
    if (!r) return r;
    const std::wstring_view t = trim(r.value());
    if (t.empty()) return Result<std::wstring>::fail(std::wstring(what) + L" is empty");
    return std::wstring(t);
}

}  // namespace

Result<std::wstring> windowsName(const Result<std::int64_t>& build, const Result<std::wstring>& productName) {
    const bool win11 = build && *build >= kFirstWindows11Build;
    if (productName && !trim(productName.value()).empty()) {
        std::wstring name(trim(productName.value()));
        constexpr std::wstring_view kWin10 = L"Windows 10";
        if (win11 && name.compare(0, kWin10.size(), kWin10) == 0) name.replace(0, kWin10.size(), L"Windows 11");
        return name;
    }
    if (build && *build >= kFirstWindows11Build) return std::wstring(L"Windows 11");
    if (build && *build >= 10240) return std::wstring(L"Windows 10");
    return Result<std::wstring>::fail(L"ProductName is unavailable and the build number does not identify the Windows family (" +
                                      (productName ? std::wstring(L"empty") : productName.error()) + L")");
}

OsIdentity identifyOs(const OsRegistry& raw) {
    OsIdentity id;

    Result<std::int64_t> build = Result<std::int64_t>::fail(L"CurrentBuildNumber is unavailable");
    if (raw.buildNumber) {
        const auto parsed = parseInt64(trim(raw.buildNumber.value()));
        build = parsed ? Result<std::int64_t>(*parsed)
                       : Result<std::int64_t>::fail(L"CurrentBuildNumber \"" + raw.buildNumber.value() + L"\" is not a number");
    } else {
        build = Result<std::int64_t>::fail(raw.buildNumber.error());
    }
    id.buildNumber = build;

    id.name = windowsName(build, raw.productName);
    id.edition = nonEmpty(raw.editionId, L"EditionID");

    // DisplayVersion supersedes ReleaseId on Windows 10 20H2+ and Windows 11.
    const Result<std::wstring> display = nonEmpty(raw.displayVersion, L"DisplayVersion");
    const Result<std::wstring> release = nonEmpty(raw.releaseId, L"ReleaseId");
    if (display) id.version = display;
    else if (release) id.version = release;
    else id.version = Result<std::wstring>::fail(L"Neither DisplayVersion nor ReleaseId is available (" + display.error() + L"; " + release.error() + L")");

    if (build) {
        std::wstring text = std::to_wstring(*build);
        if (raw.ubr) text += L"." + std::to_wstring(*raw.ubr);
        id.build = text;
    } else {
        id.build = Result<std::wstring>::fail(build.error());
    }

    if (raw.installDateUnixS) {
        // Windows stores 0 on some imaged/sysprepped installs; that is "unknown", not 1970.
        if (*raw.installDateUnixS > 0) id.installUnixMs = *raw.installDateUnixS * 1000;
        else id.installUnixMs = Result<std::int64_t>::fail(L"InstallDate is 0 (not recorded on this installation)");
    } else {
        id.installUnixMs = Result<std::int64_t>::fail(raw.installDateUnixS.error());
    }
    return id;
}

}  // namespace pchc::overview

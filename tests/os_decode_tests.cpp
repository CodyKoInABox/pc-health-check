#include "core/cim.h"
#include "core/os/decode.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::os;

TEST_CASE("os decode: Security Center product state") {
    // Values seen from Windows Defender: 0x61100 on + current, 0x60100 off, 0x61110 on + outdated.
    CHECK(decodeAvProductState(0x61100).enabled && decodeAvProductState(0x61100).upToDate);
    CHECK(!decodeAvProductState(0x60100).enabled);
    CHECK(decodeAvProductState(0x61110).enabled && !decodeAvProductState(0x61110).upToDate);
    CHECK(decodeAvProductState(0x41000).enabled);  // third-party product
    CHECK(!decodeAvProductState(0x62100).enabled);  // snoozed
}

TEST_CASE("os decode: UAC slider positions") {
    CHECK(decodeUac({}, {}, {}).description == L"Notify only when apps make changes (default)");
    CHECK(decodeUac(1, 2, 1).description == L"Always notify");
    CHECK(decodeUac(1, 5, 0).description.find(L"do not dim") != std::wstring::npos);
    const auto never = decodeUac(1, 0, 0);
    CHECK(never.enabled && !never.prompts && never.description.starts_with(L"Never notify"));
    const auto off = decodeUac(0, 5, 1);
    CHECK(!off.enabled && !off.prompts);
    CHECK(decodeUac(1, 1, 1).description == L"Custom (ConsentPromptBehaviorAdmin = 1)");
}

TEST_CASE("os decode: names") {
    CHECK(licenseStatusName(1) == L"Licensed (activated)");
    CHECK(licenseStatusName(9) == L"Unknown (9)");
    CHECK(bitLockerShellStatusName(5) == L"Suspended" && bitLockerShellStatusName(2) == L"Off");
    CHECK(bitLockerProtectionStatusName(1) == L"On");
    CHECK(vbsStatusName(2) == L"Running");
    CHECK(optionalFeatureStateName(1) == L"Enabled" && optionalFeatureStateName(3) == L"Not present");
}

TEST_CASE("os decode: Device Guard service lists") {
    CHECK(deviceGuardHasService(L"1; 2", 2));
    CHECK(deviceGuardHasService(L"2", 2));
    CHECK(!deviceGuardHasService(L"1", 2));
    CHECK(!deviceGuardHasService(L"", 2));
    CHECK(!deviceGuardHasService(L"12; 22", 2));
}

TEST_CASE("os decode: hotfix install dates") {
    CHECK(parseHotfixDate(L"11/14/2026") == daysFromCivil(2026, 11, 14));
    CHECK(parseHotfixDate(L" 1/2/2025 ") == daysFromCivil(2025, 1, 2));
    CHECK(parseHotfixDate(L"20261114") == daysFromCivil(2026, 11, 14));
    // 2026-11-14 00:00 UTC as a FILETIME.
    const std::uint64_t ft = static_cast<std::uint64_t>(daysFromCivil(2026, 11, 14)) * 864000000000ull + 116444736000000000ull;
    wchar_t buf[17];
    for (int k = 0; k < 16; ++k) buf[k] = L"0123456789abcdef"[(ft >> (60 - 4 * k)) & 0xF];
    buf[16] = 0;
    CHECK(parseHotfixDate(buf) == daysFromCivil(2026, 11, 14));
    CHECK(!parseHotfixDate(L"").has_value());
    CHECK(!parseHotfixDate(L"13/40/2026").has_value());
    CHECK(!parseHotfixDate(L"yesterday").has_value());
}

TEST_CASE("os decode: Defender updates are told apart from Windows updates") {
    CHECK(isDefenderUpdate(L"Security Intelligence Update for Microsoft Defender Antivirus - KB2267602 (Version 1.465.33.0) - Current Channel (Broad)"));
    CHECK(isDefenderUpdate(L"Definition Update for Windows Defender Antivirus - KB2267602 (Definition 1.255.1.0)"));
    CHECK(isDefenderUpdate(L"Update de Inteligencia de Seguranca - KB2267602 (Versao 1.465.33.0)"));  // Another language: the KB number matches.
    CHECK(isDefenderUpdate(L"definition update for microsoft defender antivirus"));
    CHECK(!isDefenderUpdate(L"2026-11 Cumulative Update for Windows 11 Version 24H2 for x64-based Systems (KB5068861)"));
    CHECK(!isDefenderUpdate(L"Windows Malicious Software Removal Tool x64 - v5.131 (KB890830)"));
    CHECK(isDefenderUpdate(L"Update for Microsoft Defender Antivirus antimalware platform - KB4052623 (Version 4.18.26110.5) - Current Channel (Staged)"));
    CHECK(isDefenderUpdate(L"Atualizacao da plataforma - KB4052623 (Versao 4.18.26110.5)"));  // Another language: the KB number matches.
    CHECK(!isDefenderUpdate(L""));
}

#include "core/rules/facts.h"
#include "core/rules/os_security.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

Status statusIn(Category cat, std::initializer_list<Kv> facts, const wchar_t* id) {
    const auto all = evaluateRules(reportOf({component(cat, L"X", facts)}));
    const Finding* f = find(all, id);
    return f ? f->status : static_cast<Status>(255);
}
constexpr Status kNone = static_cast<Status>(255);
Status os(std::initializer_list<Kv> facts, const wchar_t* id) { return statusIn(Category::OsIntegrity, facts, id); }
Status sec(std::initializer_list<Kv> facts, const wchar_t* id) { return statusIn(Category::Security, facts, id); }

}  // namespace

TEST_CASE("os rules: last sfc result") {
    CHECK(os({{fact::kOsSfcUnrepairedFiles, i(2)}, {fact::kOsSfcRepairedFiles, i(1)}}, L"os.sfc-result") == Status::Possible);
    CHECK(os({{fact::kOsSfcUnrepairedFiles, i(0)}, {fact::kOsSfcRepairedFiles, i(3)}}, L"os.sfc-result") == Status::Info);
    CHECK(os({{fact::kOsSfcUnrepairedFiles, i(0)}, {fact::kOsSfcCompleted, b(false)}}, L"os.sfc-result") == Status::Info);
    CHECK(os({{fact::kOsSfcUnrepairedFiles, i(0)}, {fact::kOsSfcCompleted, b(true)}}, L"os.sfc-result") == Status::Ok);
    CHECK(os({}, L"os.sfc-result") == kNone);
}

TEST_CASE("os rules: Windows Update") {
    CHECK(os({{fact::kOsUpdateServiceDisabled, b(true)}}, L"os.update-service") == Status::Possible);
    CHECK(os({{fact::kOsUpdateServiceDisabled, b(false)}}, L"os.update-service") == Status::Ok);
    CHECK(os({{fact::kOsDaysSinceLastUpdate, i(59)}}, L"os.update-age") == Status::Ok);
    CHECK(os({{fact::kOsDaysSinceLastUpdate, i(60)}}, L"os.update-age") == Status::Possible);
    CHECK(os({{fact::kOsDaysSinceLastUpdate, na(L"history not readable")}}, L"os.update-age") == Status::Unavailable);
}

TEST_CASE("os rules: activation is information only") {
    CHECK(os({{fact::kOsActivated, b(true)}}, L"os.activation") == Status::Info);
    CHECK(os({{fact::kOsActivated, b(false)}, {fact::kOsActivationStatus, t(L"Notification mode")}}, L"os.activation") == Status::Info);
}

TEST_CASE("security rules: antivirus and Defender") {
    CHECK(sec({{fact::kSecAntivirusActive, b(false)}}, L"security.antivirus") == Status::Possible);
    CHECK(sec({{fact::kSecAntivirusActive, b(true)}, {fact::kSecAntivirusUpToDate, b(false)}}, L"security.antivirus") == Status::Possible);
    CHECK(sec({{fact::kSecAntivirusActive, b(true)}, {fact::kSecAntivirusUpToDate, b(true)}}, L"security.antivirus") == Status::Ok);
    // Defender off because another product protects the PC: info, not a problem.
    CHECK(sec({{fact::kSecDefenderRealtime, b(false)}, {fact::kSecThirdPartyAntivirusActive, b(true)}}, L"security.defender") == Status::Info);
    CHECK(sec({{fact::kSecDefenderRealtime, b(false)}, {fact::kSecThirdPartyAntivirusActive, b(false)}}, L"security.defender") == Status::Possible);
    CHECK(sec({{fact::kSecDefenderRealtime, b(true)}, {fact::kSecDefenderSignatureAgeDays, i(8)}}, L"security.defender-signatures") == Status::Possible);
    CHECK(sec({{fact::kSecDefenderRealtime, b(true)}, {fact::kSecDefenderSignatureAgeDays, i(0)}}, L"security.defender-signatures") == Status::Ok);
    CHECK(sec({{fact::kSecDefenderRealtime, b(false)}, {fact::kSecDefenderSignatureAgeDays, i(80)}}, L"security.defender-signatures") == kNone);
}

TEST_CASE("security rules: UAC, SMBv1, memory integrity, BitLocker") {
    CHECK(sec({{fact::kSecUacEnabled, b(false)}}, L"security.uac") == Status::Possible);
    CHECK(sec({{fact::kSecUacEnabled, b(true)}, {fact::kSecUacPrompts, b(false)}}, L"security.uac") == Status::Possible);
    CHECK(sec({{fact::kSecUacEnabled, b(true)}, {fact::kSecUacPrompts, b(true)}}, L"security.uac") == Status::Ok);
    CHECK(sec({{fact::kSecSmb1Enabled, b(true)}}, L"security.smb1") == Status::Possible);
    CHECK(sec({{fact::kSecSmb1Enabled, b(false)}}, L"security.smb1") == Status::Ok);
    CHECK(sec({{fact::kSecMemoryIntegrity, b(false)}}, L"security.memory-integrity") == Status::Info);
    CHECK(sec({{fact::kSecMemoryIntegrity, b(true)}}, L"security.memory-integrity") == Status::Ok);
    CHECK(sec({{fact::kSecBitLockerSystemDrive, t(L"Off")}}, L"security.bitlocker") == Status::Info);
    CHECK(sec({{fact::kSecBitLockerSystemDrive, na(L"requires administrator")}}, L"security.bitlocker") == Status::Unavailable);
}

TEST_CASE("os rules: facts on the wrong category are ignored") {
    CHECK(statusIn(Category::Storage, {{fact::kSecSmb1Enabled, b(true)}}, L"security.smb1") == kNone);
}

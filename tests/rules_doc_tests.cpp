// Keeps docs/RULES.md honest: every rule in the catalogue must be documented there.
#include <fstream>
#include <sstream>
#include <string>

#include "core/rules/rules.h"
#include "test_support.h"

using namespace pchc;

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string narrow(const wchar_t* w) {
    std::string s;
    for (; *w; ++w) s.push_back(static_cast<char>(*w));  // Rule ids are ASCII.
    return s;
}

}  // namespace

TEST_CASE("docs/RULES.md lists every rule in the catalogue") {
    const std::string doc = readFile(std::string(PCHC_SOURCE_DIR) + "/docs/RULES.md");
    CHECK(!doc.empty());
    for (const rules::RuleInfo& r : rules::ruleCatalog()) {
        const std::string row = "| `" + narrow(r.id) + "` |";
        if (doc.find(row) == std::string::npos) std::printf("  missing in docs/RULES.md: %s\n", narrow(r.id).c_str());
        CHECK(doc.find(row) != std::string::npos);
    }
}

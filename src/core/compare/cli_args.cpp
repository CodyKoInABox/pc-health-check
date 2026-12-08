#include "core/compare/cli_args.h"

namespace pchc::compare {
namespace {

bool endsWithNoCase(const std::wstring& s, std::wstring_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        wchar_t a = s[s.size() - suffix.size() + i];
        if (a >= L'A' && a <= L'Z') a = static_cast<wchar_t>(a - L'A' + L'a');
        if (a != suffix[i]) return false;
    }
    return true;
}

bool isOption(const std::wstring& s) { return s.size() > 1 && s[0] == L'-'; }

}  // namespace

std::optional<CliOptions> parseCli(const std::vector<std::wstring>& args, std::wstring& error) {
    CliOptions o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (a == L"--help" || a == L"-h" || a == L"/?" || a == L"-?") {
            o.help = true;
        } else if (a == L"--compare") {
            if (o.compare) {
                error = L"--compare was given twice.";
                return std::nullopt;
            }
            if (i + 2 >= args.size()) {
                error = L"--compare needs two report files: --compare older.json newer.json";
                return std::nullopt;
            }
            if (isOption(args[i + 1]) || isOption(args[i + 2])) {
                error = L"--compare needs two report files: --compare older.json newer.json";
                return std::nullopt;
            }
            o.compare = true;
            o.first = args[i + 1];
            o.second = args[i + 2];
            i += 2;
        } else if (a == L"--open") {
            if (i + 1 >= args.size() || isOption(args[i + 1])) {
                error = L"--open needs a report file: --open report.json";
                return std::nullopt;
            }
            if (!o.openPath.empty()) {
                error = L"--open was given twice.";
                return std::nullopt;
            }
            o.openPath = args[++i];
        } else if (a == L"--out") {
            if (i + 1 >= args.size() || isOption(args[i + 1])) {
                error = L"--out needs a file name: --out diff.html";
                return std::nullopt;
            }
            if (!o.outPath.empty()) {
                error = L"--out was given twice.";
                return std::nullopt;
            }
            o.outPath = args[++i];
        } else {
            error = L"Unknown option: " + a;
            return std::nullopt;
        }
    }
    if (!o.openPath.empty() && o.compare) {
        error = L"--open and --compare cannot be used together.";
        return std::nullopt;
    }
    if (!o.outPath.empty() && !o.compare) {
        error = L"--out only works together with --compare.";
        return std::nullopt;
    }
    if (!o.outPath.empty() && !outputKindFor(o.outPath)) {
        error = L"--out must end in .html, .htm or .txt.";
        return std::nullopt;
    }
    return o;
}

std::wstring cliUsage() {
    return L"PC Health Check\r\n\r\n"
           L"  pc-health-check.exe\r\n"
           L"      Opens the program.\r\n\r\n"
           L"  pc-health-check.exe --open REPORT.json\r\n"
           L"      Opens the program showing a saved report (nothing on this PC is checked until you\r\n"
           L"      press Start Diagnosis).\r\n\r\n"
           L"  pc-health-check.exe --compare OLDER.json NEWER.json\r\n"
           L"      Opens the program on the comparison of two saved reports.\r\n\r\n"
           L"  pc-health-check.exe --compare A.json B.json --out RESULT.html\r\n"
           L"      Writes the comparison to RESULT.html (or RESULT.txt) and exits, without a window.\r\n"
           L"      The two reports are put in time order automatically.\r\n\r\n"
           L"Exit codes for --out: 0 written, 1 bad command line, 2 a report could not be read, 3 the result could not be written.\r\n";
}

std::optional<OutputKind> outputKindFor(const std::wstring& path) {
    if (endsWithNoCase(path, L".html") || endsWithNoCase(path, L".htm")) return OutputKind::Html;
    if (endsWithNoCase(path, L".txt")) return OutputKind::Text;
    return std::nullopt;
}

}  // namespace pchc::compare

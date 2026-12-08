// Command line of the portable exe. Pure parsing so it is tested without Windows.
//
//   pc-health-check.exe                                   normal window
//   pc-health-check.exe --compare older.json newer.json   open the Compare window on two saved reports
//   pc-health-check.exe --compare a.json b.json --out diff.html   write the comparison, no window
//   pc-health-check.exe --open report.json                show a saved report in the main window
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace pchc::compare {

struct CliOptions {
    bool compare = false;
    std::wstring first, second;   // Report files, in any order (the engine sorts them by time).
    std::wstring outPath;         // Empty: open the window instead of writing a file.
    std::wstring openPath;        // Saved report to show instead of an empty window; empty: none.
    bool help = false;
};

// `args` excludes the program name. On failure returns nullopt and sets `error`.
std::optional<CliOptions> parseCli(const std::vector<std::wstring>& args, std::wstring& error);

// Usage text shown for --help and for a bad command line.
std::wstring cliUsage();

enum class OutputKind { Html, Text };
// By extension: .html/.htm -> HTML, .txt -> text. Anything else is refused so a typo cannot
// overwrite an unrelated file with a format the user did not expect.
std::optional<OutputKind> outputKindFor(const std::wstring& path);

}  // namespace pchc::compare

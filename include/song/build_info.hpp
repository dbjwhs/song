// MIT License
// Copyright (c) 2026 dbjwhs

#pragma once

#include <string>

namespace song {

/// What this copy of the library (or of songc) was built from. The commit
/// is the one checked out when it was built; a build from changed files
/// carries `dirty`. Without git the commit and the date are empty.
struct BuildInfo {
    const char* version;  ///< the project version, "1.0.0"
    const char* commit;   ///< the short git commit, "db5d9eb", or ""
    const char* date;     ///< the commit's date, "2026-12-02", or ""
    bool dirty;           ///< tracked files differed from the commit
};

/// The build this code was compiled in.
const BuildInfo& build_info() noexcept;

/// One line for a human: "1.0.0 (db5d9eb, 2026-12-02)", with "-dirty"
/// after the commit when it applies, or "1.0.0 (no git commit)".
std::string build_string();

/// The same line for any BuildInfo, which is what build_string() formats.
std::string format_build(const BuildInfo& info);

} // namespace song

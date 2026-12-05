// MIT License
// Copyright (c) 2026 dbjwhs

#include <song/build_info.hpp>

#include "song_build_info.inc"

namespace song {

const BuildInfo& build_info() noexcept {
    static const BuildInfo info{SONG_BUILD_VERSION, SONG_BUILD_COMMIT, SONG_BUILD_DATE, SONG_BUILD_DIRTY != 0};
    return info;
}

std::string format_build(const BuildInfo& info) {
    std::string out = info.version;
    if (info.commit[0] == '\0') {
        return out + " (no git commit)";
    }
    out += " (";
    out += info.commit;
    if (info.dirty) {
        out += "-dirty";
    }
    if (info.date[0] != '\0') {
        out += ", ";
        out += info.date;
    }
    return out + ")";
}

std::string build_string() {
    return format_build(build_info());
}

} // namespace song

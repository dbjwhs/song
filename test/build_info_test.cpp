// MIT License
// Copyright (c) 2026 dbjwhs

#include <gtest/gtest.h>
#include <song/song.hpp>

#include <regex>
#include <string>

using namespace song;

TEST(BuildInfoTest, FormatsEveryShape) {
    EXPECT_EQ(format_build({"1.0.0", "db5d9eb", "2026-12-02", false}), "1.0.0 (db5d9eb, 2026-12-02)");
    EXPECT_EQ(format_build({"1.0.0", "db5d9eb", "2026-12-02", true}), "1.0.0 (db5d9eb-dirty, 2026-12-02)");
    EXPECT_EQ(format_build({"1.0.0", "db5d9eb", "", false}), "1.0.0 (db5d9eb)");
    EXPECT_EQ(format_build({"1.0.0", "", "", false}), "1.0.0 (no git commit)");
}

// The stamp of this very build: a version always, and a commit and a date
// together or not at all (a build outside a git checkout has neither).
TEST(BuildInfoTest, ThisBuildIsStamped) {
    const BuildInfo& info = build_info();
    EXPECT_TRUE(std::regex_match(info.version, std::regex(R"(\d+\.\d+\.\d+)"))) << info.version;
    const std::string commit = info.commit;
    const std::string date = info.date;
    if (commit.empty()) {
        EXPECT_TRUE(date.empty());
        EXPECT_FALSE(info.dirty);
    } else {
        EXPECT_TRUE(std::regex_match(commit, std::regex("[0-9a-f]{7,40}"))) << commit;
        EXPECT_TRUE(std::regex_match(date, std::regex(R"(\d{4}-\d{2}-\d{2})"))) << date;
    }
    EXPECT_EQ(build_string(), format_build(info));
    EXPECT_EQ(build_string().rfind(info.version, 0), 0u);
}

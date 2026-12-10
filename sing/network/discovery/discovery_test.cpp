// MIT License
// Copyright (c) 2026 dbjwhs

#include <gtest/gtest.h>
#include <song/song.hpp>
#include "calculator.hpp"
#include <filesystem>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <optional>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

using namespace song;
using namespace song::calculator;

// Helper to get service path
static std::string get_service_path() {
    std::filesystem::path base = std::filesystem::current_path();

    std::vector<std::filesystem::path> candidates = {
        base / "sing" / "network" / "discovery" / "sing_network_discovery_service",
        base / "sing_network_discovery_service",
    };

    for (const auto& p : candidates) {
        if (std::filesystem::exists(p)) {
            return p.string();
        }
    }

    return (base / "sing" / "network" / "discovery" / "sing_network_discovery_service").string();
}

// A forked discovery service that cannot outlive the test that started it.
//
// The service used to be stopped by a plain call at the end of the test, and
// it inherited the test's stdout and stderr. When a connect() threw, the stop
// was skipped, the service lived on holding ctest's output pipe, and ctest
// waited on that pipe until the CI job hit its six hour limit: a failure with
// no message at all. So:
//   - the destructor stops the service, whatever path leaves the scope;
//   - its output goes to a file, never to ctest's pipe, and is printed when
//     the service stops (ctest shows it only for a failing test);
//   - SIGTERM gets five seconds, then SIGKILL, so a service that ignores the
//     signal cannot hang the test either;
//   - on Linux the kernel kills it if the test process dies first.
class ForkedService {
public:
    ForkedService(const std::string& path, const std::string& name,
                   std::chrono::milliseconds settle) {
        static std::atomic<int> counter{0};
        log_path_ = "discovery_service_" + name + "_" +
                    std::to_string(::getpid()) + "_" +
                    std::to_string(counter++) + ".log";
        pid_ = fork();
        if (pid_ == 0) {
            // Child: async-signal-safe calls only until exec.
#ifdef __linux__
            prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
            int out = open(log_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            int in = open("/dev/null", O_RDONLY);
            if (out >= 0) {
                dup2(out, STDOUT_FILENO);
                dup2(out, STDERR_FILENO);
            }
            if (in >= 0) {
                dup2(in, STDIN_FILENO);
            }
            execl(path.c_str(), path.c_str(), name.c_str(), nullptr);
            _exit(1);  // exec failed
        }
        // Parent: give the service time to bind and register with mDNS.
        std::this_thread::sleep_for(settle);
    }

    ~ForkedService() { stop(); }

    ForkedService(const ForkedService&) = delete;
    ForkedService& operator=(const ForkedService&) = delete;

    // Stops the service and prints what it logged. True when it exited on
    // SIGTERM (the clean path that deregisters from mDNS), false when it had
    // to be killed or was never started. Safe to call twice.
    bool stop() {
        if (pid_ <= 0) {
            return stopped_clean_;
        }
        kill(pid_, SIGTERM);
        int status = 0;
        bool reaped = false;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline) {
            if (waitpid(pid_, &status, WNOHANG) == pid_) {
                reaped = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        if (!reaped) {
            kill(pid_, SIGKILL);
            waitpid(pid_, &status, 0);
        }
        pid_ = -1;
        stopped_clean_ = reaped;

        std::ifstream log(log_path_);
        std::cerr << "--- " << log_path_
                  << (reaped ? "" : " (ignored SIGTERM for 5 s, killed)")
                  << " ---\n" << log.rdbuf() << "--- end ---" << std::endl;
        log.close();
        std::remove(log_path_.c_str());
        return stopped_clean_;
    }

private:
    pid_t pid_ = -1;
    bool stopped_clean_ = false;
    std::string log_path_;
};

class DiscoveryTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::string path = get_service_path();
        if (!std::filesystem::exists(path)) {
            GTEST_SKIP() << "Discovery service binary not built at " << path;
        }

        // Skip ONLY when this host genuinely has no mDNS/DNS-SD stack
        // (macOS Bonjour, or Linux with a running avahi-daemon). When it IS
        // available, the tests run for real and a failure is a failure --
        // not a skip. The old "#ifndef __APPLE__ skip" hid that Linux gained
        // Avahi support, and "catch -> skip" once hid a broken service type.
        auto discovery = create_discovery();
        if (!discovery || !discovery->is_available()) {
            GTEST_SKIP() << "mDNS/DNS-SD not available on this host";
        }

        // Each of these tests is an INDEPENDENT service scenario, so give each
        // its own instance name. ctest runs each test in its own process, and
        // a single literal name reused across rapid separate processes let a
        // just-withdrawn mDNS record briefly shadow the new one on Linux/avahi
        // (asynchronous withdrawal). That same-name-restart hazard is covered
        // explicitly by DiscoveryRestart; here, a per-process unique name
        // models independent services correctly (cf. test/discovery_test.cpp,
        // which appends the port for the same reason). The instance name must
        // match what connect() browses for, so the service, the local
        // registration, and every connect() all use instance_name_.
        instance_name_ = "calc" + std::to_string(::getpid());
        // Start the service and wait for it to register with mDNS, which can
        // take a moment.
        server_.emplace(path, instance_name_, std::chrono::milliseconds(500));

        // Register as discoverable service
        mgr_.register_discoverable_service(instance_name_, "testcalc", 1);
    }

    void TearDown() override {
        conn_.reset();
        server_.reset();  // stops the service
    }

    std::optional<ForkedService> server_;
    std::string instance_name_;
    ServiceManager mgr_;
    std::unique_ptr<ServiceConnection> conn_;
};

// =============================================================================
// mDNS Discovery Tests
// =============================================================================

// mDNS is confirmed available in SetUp, so discover-and-connect must WORK.
// A throw here is a real failure (a broken service type, a registration that
// never lands), reported loudly -- not swallowed into a skip.
TEST_F(DiscoveryTest, DiscoverAndConnect) {
    conn_ = std::make_unique<ServiceConnection>(mgr_.connect(instance_name_));
    CalculatorProxy calc(*conn_);
    EXPECT_EQ(calc.add(10, 20), 30);
}

TEST_F(DiscoveryTest, MultipleCallsAfterDiscovery) {
    conn_ = std::make_unique<ServiceConnection>(mgr_.connect(instance_name_));
    CalculatorProxy calc(*conn_);
    EXPECT_EQ(calc.add(1, 2), 3);
    EXPECT_EQ(calc.multiply(3, 4), 12);
    EXPECT_EQ(calc.subtract(10, 5), 5);
    EXPECT_EQ(calc.factorial(5), 120);
}

TEST_F(DiscoveryTest, StructReturnOverDiscovery) {
    conn_ = std::make_unique<ServiceConnection>(mgr_.connect(instance_name_));
    CalculatorProxy calc(*conn_);
    auto result = calc.divide(17, 5);
    EXPECT_EQ(result.quotient, 3);
    EXPECT_EQ(result.remainder, 2);
}

TEST_F(DiscoveryTest, ArrayOverDiscovery) {
    conn_ = std::make_unique<ServiceConnection>(mgr_.connect(instance_name_));
    CalculatorProxy calc(*conn_);
    EXPECT_EQ(calc.sum({1, 2, 3, 4, 5, 6, 7, 8, 9, 10}), 55);
}

// Regression for the mDNS staleness fix (runtime.cpp): a SIGTERM'd
// discoverable service now deregisters cleanly, so a same-name service that
// starts afterward is the one peers resolve -- not the dead prior instance on
// its now-closed port. This is savannah's node-restart path: savannahd --mdns
// re-registers the same node name with a NEW ephemeral port on every restart.
// If deregistration regresses, the second connect resolves the stale dead
// port and throws.
TEST(DiscoveryRestart, ResolvesLiveServiceAfterSameNameRestart) {
    auto discovery = create_discovery();
    if (!discovery || !discovery->is_available()) {
        GTEST_SKIP() << "mDNS/DNS-SD not available on this host";
    }
    std::string path = get_service_path();
    if (!std::filesystem::exists(path)) {
        GTEST_SKIP() << "Discovery service binary not built at " << path;
    }

    const auto settle = std::chrono::milliseconds(700);

    // First instance: register, resolve, use.
    ForkedService first(path, "calcrestart", settle);
    {
        ServiceManager mgr;
        mgr.register_discoverable_service("calcrestart", "testcalc", 1);
        auto conn = std::make_unique<ServiceConnection>(mgr.connect("calcrestart"));
        EXPECT_EQ(CalculatorProxy(*conn).add(1, 1), 2);
    }
    // Clean deregister via runtime's signal handler: its record must be gone
    // after this.
    EXPECT_TRUE(first.stop()) << "the first service did not exit on SIGTERM";

    // Same-name restart on a fresh ephemeral port. The peer must resolve THIS
    // live instance, not the stale one -- a successful RPC proves it.
    ForkedService second(path, "calcrestart", settle);
    {
        ServiceManager mgr;
        mgr.register_discoverable_service("calcrestart", "testcalc", 1);
        auto conn = std::make_unique<ServiceConnection>(mgr.connect("calcrestart"));
        EXPECT_EQ(CalculatorProxy(*conn).add(2, 3), 5);
    }
    EXPECT_TRUE(second.stop()) << "the second service did not exit on SIGTERM";
}

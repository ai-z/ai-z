#include "test_framework.h"
#include "../src/aiz/platform/linux/subprocess.h"

#include <csignal>
#include <cstdlib>
#include <fstream>
#include <pthread.h>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;
using aiz::platform::Subprocess;
using aiz::platform::commandOutput;

TEST_CASE("Bounded subprocess output requires successful completion and fits the limit") {
  REQUIRE(commandOutput({"/bin/sh", "-c", "printf hello"}) == "hello");
  REQUIRE(!commandOutput({"/bin/sh", "-c", "printf partial; exit 17"}));
  REQUIRE(!commandOutput({"/bin/sh", "-c", "head -c 65537 /dev/zero"}));
  REQUIRE(!commandOutput({"/no/such/program"}));
  REQUIRE(!commandOutput({"/bin/sh", "-c", "exec 1>&-; exec sleep 30"}, 80ms));
}

TEST_CASE("Probes can clean up on EOF and timeouts stop descendants of both helper types") {
  char path[] = "/tmp/ai-z-probe-XXXXXX";
  const int fd = mkstemp(path);
  REQUIRE(fd >= 0);
  close(fd);
  struct Cleanup {
    const char* path;
    ~Cleanup() { unlink(path); }
  } file{path};

  Subprocess probe;
  REQUIRE(probe.start({"/bin/sh", "-c", R"(printf R >&3; read -r answer <&3 || printf done >"$1")",
                       "probe", path}, true));
  char ready{};
  REQUIRE(probe.receive(&ready, 1, Subprocess::Clock::now() + 2s));
  REQUIRE(ready == 'R');
  probe.stop();
  std::string result;
  std::ifstream(path) >> result;
  REQUIRE(result == "done");

  // The shell exits first, leaving its background job holding stdout.
  REQUIRE(!commandOutput({"/bin/sh", "-c", R"((sleep 0.3; printf orphan >"$1") &)", "test", path}, 80ms));
  // The probe's grace period must not reap the leader and lose the group.
  REQUIRE(probe.start({"/bin/sh", "-c", R"((sleep 0.3; printf orphan >"$1") & printf R >&3)",
                       "probe", path}, true));
  REQUIRE(probe.receive(&ready, 1, Subprocess::Clock::now() + 2s));
  REQUIRE(!probe.receive(&ready, 1, Subprocess::Clock::now() + 80ms));
  probe.stop();
  std::this_thread::sleep_for(350ms);
  result.clear();
  std::ifstream(path) >> result;
  REQUIRE(result == "done");
}

TEST_CASE("A short or interrupted reply cannot restart the probe deadline") {
  using Clock = Subprocess::Clock;
  char data[5]{};
  Subprocess child;
  REQUIRE(child.start({"/bin/sh", "-c", "printf ab"}));
  REQUIRE(!child.receive(data, sizeof(data), Clock::now() + 1s));
  child.stop();
  REQUIRE(!child.running());

  struct SignalGuard {
    struct sigaction before{};
    ~SignalGuard() { sigaction(SIGUSR1, &before, nullptr); }
  } guard;
  struct sigaction action{};
  action.sa_handler = [](int) {};
  sigemptyset(&action.sa_mask);
  REQUIRE(sigaction(SIGUSR1, &action, &guard.before) == 0);
  REQUIRE(child.start({"/bin/sh", "-c", "printf ab; exec sleep 30"}));
  const auto start = Clock::now();
  const auto target = pthread_self();
  std::jthread signals([target](std::stop_token stop) {
    while (!stop.stop_requested()) {
      pthread_kill(target, SIGUSR1);
      std::this_thread::sleep_for(5ms);
    }
  });
  const bool complete = child.receive(data, sizeof(data), start + 80ms);
  signals.request_stop();
  child.stop();
  REQUIRE(!complete);
  REQUIRE(Clock::now() - start < 2s);
}

// SPDX-License-Identifier: MIT
#include "driver_probe.h"

#include <string_view>
#include <sys/socket.h>

int main(int argc, char** argv) {
  using namespace aiz::platform;
  using namespace aiz::platform::probe;
  if (argc != 2 || std::string_view(argv[1]) != "--probe") return 1;
  Request request{};
  for (;;) {
    const auto n = recv(Subprocess::probeFd, &request, sizeof(request), MSG_WAITALL);
    if (n == 0) return 0;
    if (n != sizeof(request) || request.protocol != version) return 1;
    const bool amd = request.operation == Operation::RocmCount || request.operation == Operation::RocmDevice;
    if (!(amd ? serveRocm(request) : serveNvml(request))) return 1;
  }
}

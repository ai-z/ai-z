#include <aiz/aiz.h>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  aiz::GpuSampler gpus;
  aiz::Metrics metrics(gpus);
  metrics.prime();
  std::this_thread::sleep_for(std::chrono::seconds{1});
  std::cout << aiz::toJson(metrics.sample()) << '\n';
}

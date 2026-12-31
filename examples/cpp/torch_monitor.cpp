// Compare synchronized matrix-product latency on the first visible CUDA device.
#include <aiz/aiz.h>
#include <ATen/ATen.h>
#include <torch/cuda.h>
#include <cuda_runtime_api.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <future>
#include <iostream>


using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Trial {
  std::size_t products = 0;
  double elapsedMs = 0;
  float check = 0;
};

Trial measure(const at::Tensor& weights) {
  at::mm(weights, weights);
  torch::cuda::synchronize(weights.get_device());
  Trial trial;
  const auto start = Clock::now();
  at::Tensor output;
  do {
    output = at::mm(weights, weights);
    torch::cuda::synchronize(weights.get_device());
    ++trial.products;
  } while (Clock::now() - start < 2s);
  trial.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  trial.check = output[0][0].item<float>();
  return trial;
}

int main() {
  if (!torch::cuda::is_available()) return 1;
  auto weights = at::ones({1024, 1024}, at::TensorOptions().device(at::kCUDA, 0));
  char address[32]{};
  if (cudaDeviceGetPCIBusId(address, sizeof(address), weights.get_device()) != cudaSuccess) return 1;
  std::string pci(address);
  std::transform(pci.begin(), pci.end(), pci.begin(), [](unsigned char c) { return std::tolower(c); });

  const auto baseline = std::async(std::launch::async, measure, weights).get();
  aiz::GpuSampler sampler;
  const auto inventory = sampler.sample();
  const auto matches = [&](const auto& gpu) { return gpu.pciSlotName == pci; };
  if (std::none_of(inventory.begin(), inventory.end(), matches)) {
    std::cerr << "No AI-Z adapter matched " << pci << '\n';
    return 1;
  }

  auto workload = std::async(std::launch::async, measure, weights);
  auto next = Clock::now();
  do {
    for (const auto& gpu : sampler.sample()) {
      if (matches(gpu)) std::cout << aiz::toJson(gpu) << '\n';
    }
    next = std::max(next + 250ms, Clock::now());
  } while (workload.wait_until(next) != std::future_status::ready);
  const auto monitored = workload.get();
  std::cout << pci << ", mean milliseconds/product without sampling: "
            << baseline.elapsedMs / baseline.products << ", with 250 ms sampling: "
            << monitored.elapsedMs / monitored.products << '\n';
  return baseline.check == 1024 && monitored.check == 1024 ? 0 : 1;
}

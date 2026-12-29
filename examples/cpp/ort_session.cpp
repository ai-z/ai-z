// Run a float MatMul model (inputs A, B and output Y) alongside AI-Z.
#include <aiz/aiz.h>
#include <onnxruntime_cxx_api.h>

#include <array>
#include <iostream>

int main(int argc, char** argv) {
  const bool cuda = argc == 3 && std::string_view(argv[2]) == "--cuda";
  if (argc != 2 && !cuda) {
    std::cerr << "Usage: ort-session matmul.onnx [--cuda]\n";
    return 2;
  }
  Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "sdk-example");
  Ort::SessionOptions options;
  options.SetIntraOpNumThreads(1);
  if (cuda) {
    options.AppendExecutionProvider_CUDA(OrtCUDAProviderOptions{});
    options.AddConfigEntry("session.disable_cpu_ep_fallback", "1");
  }
  const std::filesystem::path model(argv[1]);
  Ort::Session session(env, model.c_str(), options);
  auto check = [&] {
    auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const std::array<int64_t, 2> shape{2, 2};
    std::array<float, 4> a{1, 2, 3, 4}, b{2, 0, 0, 3};
    std::array<Ort::Value, 2> inputs{
        Ort::Value::CreateTensor<float>(memory, a.data(), a.size(), shape.data(), shape.size()),
        Ort::Value::CreateTensor<float>(memory, b.data(), b.size(), shape.data(), shape.size())};
    const char* names[]{"A", "B"};
    const char* output[]{"Y"};
    auto result = session.Run(Ort::RunOptions{}, names, inputs.data(), inputs.size(), output, 1);
    if (result[0].GetTensorTypeAndShapeInfo().GetElementCount() != 4) return false;
    const float* values = result[0].GetTensorData<float>();
    return values[0] == 2 && values[1] == 6 && values[2] == 6 && values[3] == 12;
  };
  if (!check()) return 1;
  std::cout << aiz::metricsSnapshotJson() << '\n';
  if (!check()) return 1;
  aiz::BenchmarkFilter filter;
  filter.device = "cpu";
  filter.metrics = std::vector<std::string>{"matmul"};
  const auto results = aiz::benchmark(filter);
  if (results.size() != 1) return 1;
  std::cout << results.front().summary << '\n';
  return results.front().success && check() ? 0 : 1;
}

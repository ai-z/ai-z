#include "benchmark_cli.h"
#include "tui/ncurses_bench_rows.h"
#include "bench/benchmark_metric.h"

#include <aiz/config/config.h>
#include <aiz/i18n.h>

#include <clocale>
#include <cstdlib>
#include <iostream>
#include <string_view>

namespace aiz::cli {

int runBenchmark(int argc, char** argv) {
  constexpr std::string_view usage = "Usage: ai-z benchmark [--lang TAG] [--category basic|inference|memory|projections|streaming|attention|blocks]\n";
  std::string_view language;
  BenchCategory category = BenchCategory::Basic;
  for (int i = 0; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      std::cout << usage << "Run an available suite (default: basic).\n"
                           "Inference tests prefill, weight offload, CPU/GPU splits, quantized GEMV and KV attention.\n"
                           "Projections sweeps shapes and formats. Streaming tunes uploads and CPU/GPU splits.\n"
                           "Attention compares KV caches. Blocks tests complete decoder layers.\n"
                           "Memory compares copy sizes.\n"
                           "Progress goes to stderr and the results table to stdout.\n"
                           "Exit status is 1 if a benchmark fails. Unavailable tests are skipped.\n";
      return 0;
    }
    if (arg == "--category" || arg.starts_with("--category=")) {
      const auto key = arg == "--category" && i + 1 < argc ? std::string_view(argv[++i]) :
                       arg.starts_with("--category=") ? arg.substr(11) : std::string_view{};
      if (const auto parsed = bench::parseCategory(key)) { category = *parsed; continue; }
      std::cerr << usage;
      return 1;
    } else if (arg == "--lang" && i + 1 < argc && !std::string_view(argv[i + 1]).starts_with("-")) {
      language = argv[++i];
    } else if (arg.starts_with("--lang=")) {
      language = arg.substr(7);
    } else {
      std::cerr << usage;
      return 1;
    }
    if (language.empty()) {
      std::cerr << usage;
      return 1;
    }
  }
  const auto config = Config::load();
  if (language.empty()) {
    if (const char* env = std::getenv("AI_Z_LANG")) language = env;
  }
  std::setlocale(LC_CTYPE, "");
  i18n::setLanguageTag(language.empty() ? (config.language.empty() ? i18n::systemLanguageTag() : config.language)
                                        : std::string(language));
  return ncurses::printBenchmarkTable(category);
}

}  // namespace aiz::cli

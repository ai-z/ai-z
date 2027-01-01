#include "llm_measure.h"
#include "llm_weights.h"

namespace aiz::bench::llm {
namespace {

using M = BenchMetric;
using Vector = std::vector<float>;
constexpr unsigned width = 128;

unsigned cacheCode(unsigned head, unsigned token, unsigned d, bool value) {
  return level(head * 100000007u + token * 257 + d + (value ? 128 : 0));
}

struct Attention {
  Device& gpu;
  Cache c;
  std::vector<std::uint16_t> host;
  void *data, *mapping, *parts;

  Attention(Device& device, Cache shape) : gpu(device), c(shape), host(c.bytes() / 2) {
    std::vector<unsigned> map(c.pages());
    for (unsigned i = 0; i < map.size(); ++i) map[i] = c.paged ? (17 * i + 5) % c.pages() : i;
    for (unsigned b = 0; b < c.batch; ++b) {
      for (unsigned page = 0; page < c.pages(); ++page) {
        for (unsigned h = 0; h < c.heads; ++h) {
          auto* dst = host.data() + ((b * c.pages() + map[page]) * c.heads + h) * 2 * width * width;
          for (unsigned d = 0; d < 2 * width; ++d) {
            for (unsigned i = 0; i < width; ++i) {
              const auto code = cacheCode(b * c.heads + h, page * width + i, d % width, d >= width);
              dst[d * width + i] = half[code];
            }
          }
        }
      }
    }
    mapping = gpu.input(map);
    parts = gpu.allocate(c.vectors() * c.pages() * (width + 2) * sizeof(float));
    if (c.offload) data = gpu.allocate(c.bytes() / c.pages() * c.tiles());
    else {
      data = gpu.input(host);
      std::vector<std::uint16_t>().swap(host);
    }
  }

  void apply(void* query, void* dst, bool append) {
    for (unsigned page = 0; page < c.pages(); page += c.tiles()) {
      if (c.offload) {
        const auto bytes = c.bytes() / c.pages();
        gpu.upload(data, host.data() + page * bytes / 2, c.tiles() * bytes);
      }
      gpu.launch("page_attention", c.vectors() * c.tiles(),
                 {query, data, mapping, parts, c.queries, c.heads, c.rows, c.pages(), page, c.tiles(),
                  unsigned(c.paged)});
    }
    gpu.launch("finish_attention", c.vectors(),
               {parts, dst, query, c.queries, c.heads, c.pages(), c.rows, unsigned(append)});
  }

  // Compute the reference in logical token order, independently of page
  // layout, GPU softmax reductions and the order used to upload the cache.
  void reference(const Vector& q, unsigned v, bool append, float* out) const {
    const auto head = v % c.queries / (c.queries / c.heads);
    const auto batchHead = v / (c.queries * c.rows) * c.heads + head;
    const auto tokens = c.rows > 1 ? (v / c.queries) % c.rows + 1 : c.tokens;
    auto element = [&](unsigned t, unsigned d, bool value) {
      if (t == tokens) return q[(c.queries + head + (value ? c.heads : 0)) * width + d];
      return levels[cacheCode(batchHead, t, d, value)];
    };
    std::vector<double> scores(tokens + (append ? 1 : 0));
    for (unsigned t = 0; t < scores.size(); ++t) {
      for (unsigned d = 0; d < width; ++d)
        scores[t] += double(q[v * width + d]) * element(t, d, false);
      scores[t] /= std::sqrt(double(width));
    }
    const double peak = *std::max_element(scores.begin(), scores.end());
    double total = 0;
    std::array<double, width> sums{};
    for (unsigned t = 0; t < scores.size(); ++t) {
      const double p = std::exp(scores[t] - peak);
      total += p;
      for (unsigned d = 0; d < width; ++d) sums[d] += p * element(t, d, true);
    }
    for (unsigned d = 0; d < width; ++d) out[d] = static_cast<float>(sums[d] / total);
  }
};

BenchResult attention(Device& gpu, M metric) {
  const auto c = cache(metric);
  Attention kv(gpu, c);
  Vector q(c.vectors() * width);
  for (unsigned i = 0; i < q.size(); ++i) q[i] = levels[level(i + 113)];
  auto* query = gpu.input(q);
  Output output(gpu, c.vectors() * width);
  std::vector<std::pair<unsigned, Vector>> references;
  for (unsigned b = 0; b < c.batch; ++b) {
    for (unsigned r : {0u, c.rows / 2, c.rows - 1}) {
      for (unsigned h : {0u, c.queries / c.heads - 1, c.queries / 2, c.queries - 1}) {
        const auto v = (b * c.rows + r) * c.queries + h;
        auto& ref = references.emplace_back(v, Vector(width));
        kv.reference(q, v, false, ref.second.data());
      }
      if (c.rows == 1) break;
    }
  }
  const auto timing = measure(c.rows == 1 && !c.offload && c.tokens <= 16384 ? 101 : 5,
      [&] { kv.apply(query, output.ptr, false); }, [&] { output.reset(); }, [&] {
        output.read();
        for (auto x : output.values) if (!std::isfinite(x)) throw std::runtime_error("Unwritten attention output");
        for (const auto& [v, ref] : references)
          for (unsigned d = 0; d < width; ++d) requireNear(output.values[v * width + d], ref[d], 5e-5);
      });
  std::ostringstream work;
  work << c.queries << " Q / " << c.heads << " KV heads x 128, FP16 KV, batch " << c.batch << ", " << c.tokens
       << " tokens, " << (c.rows > 1 ? "causal prefill" : "decode")
       << (c.offload ? ", host KV in 4-page uploads" : c.paged ? ", permuted pages" : ", resident")
       << ", logical KV bytes, host elapsed";
  // Each causal query sees its own prefix. Count shared K/V heads once per
  // query, independent of actual reads, reuse in caches, or GPU page padding.
  const double bytes = double(c.bytes()) * (c.rows + 1) / 2;
  return result(metric, bytes / timing.seconds / 1e9, work.str(), timing.latency());
}

struct BlockMatrix {
  Projection shape;
  unsigned seed;
  std::vector<std::uint8_t> host;
  void* weights;

  BlockMatrix(Device& gpu, unsigned k, unsigned n, unsigned salt, void* slot)
      : shape{k, n, Format::Half}, seed(salt), host(packWeights(shape, salt)), weights(slot) {
    // Scale the exact powers of two by 1/32 to keep residuals well scaled.
    for (std::size_t i = 1; i < host.size(); i += 2) host[i] -= 5 * 4;
    if (!slot) {
      weights = gpu.input(host);
      std::vector<std::uint8_t>().swap(host);
    }
  }

  void apply(Device& gpu, void* input, void* output) const {
    if (!host.empty()) gpu.upload(weights, host.data(), host.size());
    linear(gpu, shape, input, weights, output);
  }

  Vector reference(const Vector& input) const {
    Vector output(shape.cols);
    for (unsigned col = 0; col < shape.cols; ++col) {
      double sum = 0;
      for (unsigned k = 0; k < shape.depth; ++k)
        sum += double(input[k]) * weightValue(Format::Half, col * shape.depth + k, seed) / 32;
      output[col] = static_cast<float>(sum);
    }
    return output;
  }
};

Vector normalized(Vector x) {
  double sum = 0;
  for (const auto v : x) sum += double(v) * v;
  const auto factor = 1 / std::sqrt(sum / x.size() + 1e-5);
  for (auto& v : x) v = static_cast<float>(v * factor);
  return x;
}

BenchResult block(Device& gpu, M metric) {
  const bool small = metric <= M::SmallStream;
  const unsigned hidden = small ? 1024 : 2048, ffn = small ? 2816 : 5504;
  const unsigned qHeads = hidden / width, kvHeads = qHeads / 4;
  const unsigned qkvSize = hidden + 2 * kvHeads * width;
  const bool streamAll = metric == M::SmallStream || metric == M::MediumStream;
  const bool streamFfn = streamAll || metric == M::SmallFfn || metric == M::MediumFfn;
  const Cache c{qHeads, kvHeads, small ? 1024u : 4096u};
  Attention kv(gpu, c);
  // A single slot fits the largest matrix (fused gate and up projections).
  auto* slot = streamFfn ? gpu.allocate(2 * hidden * ffn * sizeof(std::uint16_t)) : nullptr;
  BlockMatrix qkv(gpu, hidden, qkvSize, 107, streamAll ? slot : nullptr);
  BlockMatrix output(gpu, hidden, hidden, 389, streamAll ? slot : nullptr);
  BlockMatrix up(gpu, hidden, 2 * ffn, 811, slot);
  BlockMatrix down(gpu, ffn, hidden, 1367, slot);
  Vector x(hidden);
  for (unsigned i = 0; i < hidden; ++i) x[i] = levels[level(i + 13)];
  auto* input = gpu.input(x);
  auto* norm = gpu.allocate(hidden * sizeof(float));
  auto* q = gpu.allocate(qkvSize * sizeof(float));
  auto* context = gpu.allocate(hidden * sizeof(float));
  auto* residual = gpu.allocate(hidden * sizeof(float));
  auto* gate = gpu.allocate(2 * ffn * sizeof(float));
  Output out(gpu, hidden);

  const auto query = qkv.reference(normalized(x));
  Vector attn(hidden);
  for (unsigned h = 0; h < qHeads; ++h) kv.reference(query, h, true, attn.data() + h * width);
  auto skip = output.reference(attn);
  for (unsigned i = 0; i < hidden; ++i) skip[i] += x[i];
  auto f = up.reference(normalized(skip));
  for (unsigned i = 0; i < ffn; ++i) f[i] *= f[ffn + i] / (1 + std::exp(-f[i]));
  auto expected = down.reference(f);
  for (unsigned i = 0; i < hidden; ++i) expected[i] += skip[i];

  const auto timing = measure(5, [&] {
    gpu.launch("rms", 1, {input, norm, hidden});
    qkv.apply(gpu, norm, q);
    kv.apply(q, context, true);
    output.apply(gpu, context, residual);
    gpu.launch("residual", hidden / width, {input, residual});
    gpu.launch("rms", 1, {residual, norm, hidden});
    up.apply(gpu, norm, gate);
    gpu.launch("swiglu", ffn / width, {gate, ffn});
    down.apply(gpu, gate, out.ptr);
    gpu.launch("residual", hidden / width, {residual, out.ptr});
  }, [&] { out.reset(); }, [&] {
    out.read();
    for (unsigned i = 0; i < hidden; ++i) requireNear(out.values[i], expected[i], 2e-4);
  });
  const auto weights = qkv.shape.bytes() + output.shape.bytes() + up.shape.bytes() + down.shape.bytes();
  const auto uploads = qkv.host.size() + output.host.size() + up.host.size() + down.host.size();
  const double ops = double(weights) + 4.0 * hidden * (c.tokens + 1);
  std::ostringstream work, detail;
  work << hidden << " hidden, " << ffn << " FFN, " << qHeads << "/" << kvHeads << " GQA, "
       << c.tokens << " cached, FP16 weights and KV, " << uploads / 1048576.0
       << " MiB uploaded per pass, projection and attention FLOPs, host elapsed";
  detail << timing.latency("ms/block") << ", " << std::fixed << std::setprecision(2)
         << 1 / timing.seconds << " blocks/s, " << (weights + c.bytes()) / timing.seconds / 1e9
         << " GB/s logical weights + KV";
  return result(metric, ops / timing.seconds / 1e9, work.str(), detail.str());
}
}  // namespace

BenchResult decoder(Device& gpu, BenchMetric metric) {
  return describe(metric).category == BenchCategory::Attention ? attention(gpu, metric) : block(gpu, metric);
}

}  // namespace aiz::bench::llm

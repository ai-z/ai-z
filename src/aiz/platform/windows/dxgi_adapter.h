#pragma once

#include <dxgi1_4.h>
#include <memory>

namespace aiz::platform {

struct ReleaseDxgi {
  template<class T>
  void operator()(T* object) const { object->Release(); }
};

template<class T>
std::unique_ptr<T, ReleaseDxgi> dxgiAdapter(LUID luid) {
  IDXGIFactory4* raw = nullptr;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&raw)))) return {};
  std::unique_ptr<IDXGIFactory4, ReleaseDxgi> factory(raw);
  T* adapter = nullptr;
  if (FAILED(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter)))) return {};
  return std::unique_ptr<T, ReleaseDxgi>(adapter);
}

}  // namespace aiz::platform

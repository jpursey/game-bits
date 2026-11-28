// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_view.h"

#include <utility>

#include "absl/memory/memory.h"

namespace gb {

std::unique_ptr<WebGpuView> WebGpuView::Create(
    RenderPass* pass, WebGpuBindingLayout* binding_layout, int view_order) {
  return absl::WrapUnique(
      new WebGpuView(pass, binding_layout, view_order,
                     binding_layout->CreateViewBindingData()));
}

}  // namespace gb

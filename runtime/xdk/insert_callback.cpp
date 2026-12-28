#include "xdk/insert_callback.h"

namespace d3d {

void InsertCallbackPush::Reset() {
    routine = 0;
    context = 0;
}

bool IsInsertCallbackMethod(uint32_t) { return false; }

void RunInsertCallback(X86Context&, uint32_t, uint32_t) {}

void InsertCallbackPush::OnMethod(uint32_t method, uint32_t value) {
    if (method == kPushZStencilClear) routine = value;
    else if (method == kPushColorClear) context = value;
}

}  // namespace d3d

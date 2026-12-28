#include "xdk/insert_callback.h"

#include "kernel/kernel.h"

namespace d3d {

void InsertCallbackPush::Reset() {
    routine = 0;
    context = 0;
}

bool IsInsertCallbackMethod(uint32_t nop_param) {
    if (nop_param == 0x314 || nop_param == 0x318) return true;
    if (!nop_param || nop_param >= 0x300) return false;
    uint32_t type = nop_param & 0x1F;
    return type == 6 || type == 7;
}

void RunInsertCallback(X86Context& ctx, uint32_t routine, uint32_t context) {
    if (!routine) return;
    kernel::CallGuest(ctx, routine, {context});
}

void InsertCallbackPush::OnMethod(uint32_t method, uint32_t value) {
    if (method == kPushZStencilClear) routine = value;
    else if (method == kPushColorClear) context = value;
    else if (method == kPushNop && IsInsertCallbackMethod(value))
        RunInsertCallback(kernel::CurrentContext(), routine, context);
}

}  // namespace d3d

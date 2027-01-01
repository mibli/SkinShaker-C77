#pragma once

#include "NativeItemAccess.hpp"

#include <ironfixer/LiveAssemblyDiscovery.hpp>

namespace IronFixer::Detail {

// Native-only access. The retained handles never cross the execution boundary.
struct NativeLiveAssembly {
    LiveAssemblySnapshot snapshot;
    ScriptHandle owner;
    ScriptHandle item;
};

using NativeLiveAssemblyRead = std::variant<NativeLiveAssembly, LiveAssemblyFailure>;

// Called only on the verified engine context. Reacquires and rechecks the exact equipped slot.
NativeLiveAssemblyRead ReadNativeLiveAssembly(ItemOwnerContext context,
                                              const LifecycleToken& token,
                                              std::vector<MountedAnimation>* animations = nullptr);

} // namespace IronFixer::Detail

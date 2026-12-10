#pragma once

class IPluginInterface;

namespace ghost {
namespace epic { IPluginInterface* CreatePlugin(); }
namespace steam { IPluginInterface* CreatePlugin(); }

// Each plugin's destructor: GetPluginInterface creates a new plugin next time.
// The DLL can stay loaded after the SDK deletes the plugin (backend/departure.h),
// so a later enable must not get the deleted one back.
void PluginDeleted(IPluginInterface* plugin);
} // namespace ghost

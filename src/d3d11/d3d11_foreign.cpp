#include "d3d11_foreign.h"

#include "../util/log/log.h"
#include "../util/util_string.h"

namespace dxvk {

  std::atomic<PFN_dxvkResolveForeignObject> g_foreignResolver = { nullptr };

  namespace {

    // This module's image, where the vtables of every D3D11 object DXVK makes live.
    struct ImageRange {
      uintptr_t begin = 0;
      uintptr_t end   = 0;
    };

    ImageRange OwnImage() {
      ImageRange range;
#ifdef _WIN32
      HMODULE module = nullptr;
      if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&g_foreignResolver), &module) || !module)
        return range;
      const auto base = reinterpret_cast<uintptr_t>(module);
      const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
      if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return range;
      const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
      if (nt->Signature != IMAGE_NT_SIGNATURE)
        return range;
      range.begin = base;
      range.end   = base + nt->OptionalHeader.SizeOfImage;
#endif
      return range;
    }

    const ImageRange g_ownImage = OwnImage();

    std::atomic<uint32_t> g_resolvedLogs = { 0u };
    std::atomic<uint32_t> g_droppedLogs  = { 0u };

    constexpr uint32_t MaxForeignLogs = 8u;

  }

  uintptr_t g_ownImageBegin = g_ownImage.begin;
  uintptr_t g_ownImageEnd   = g_ownImage.end;


  IUnknown* ResolveForeignObject(PFN_dxvkResolveForeignObject resolver, IUnknown* pObject) {
    IUnknown* resolved = resolver(pObject);

    if (likely(resolved && IsOwnD3D11Object(resolved))) {
      if (g_resolvedLogs.fetch_add(1u, std::memory_order_relaxed) < MaxForeignLogs)
        Logger::info(str::format("D3D11: foreign object ", reinterpret_cast<void*>(pObject), " passed to a context, used as DXVK object ", reinterpret_cast<void*>(resolved)));
      return resolved;
    }

    if (g_droppedLogs.fetch_add(1u, std::memory_order_relaxed) < MaxForeignLogs)
      Logger::warn(str::format("D3D11: foreign object ", reinterpret_cast<void*>(pObject), " passed to a context stands for no DXVK object, null used instead"));
    return nullptr;
  }

}


/**
 * Registers the resolver the context entry points give foreign objects to (d3d11_foreign.h), or
 * clears it with null. The resolver runs on whatever thread makes the D3D11 call, inside it.
 */
extern "C" DLLEXPORT void __stdcall dxvkSetForeignObjectResolver(dxvk::PFN_dxvkResolveForeignObject resolver) {
  dxvk::g_foreignResolver.store(resolver, std::memory_order_release);
  dxvk::Logger::info(resolver
    ? "D3D11: foreign objects passed to a context are resolved through the registered resolver"
    : "D3D11: foreign object resolver cleared");
}

#pragma once

#include <atomic>
#include <cstdint>

#include "d3d11_include.h"

namespace dxvk {

  /*
   * Foreign objects: D3D11 views, resources and buffers that a layer above DXVK made, passed to a context
   * in place of DXVK's own. DXVK casts what it is given to its own classes, so a wrapper's object (a
   * render graph's engine handles, read by a mod straight from the engine's tables) would be read as
   * garbage. A client that hands out such objects registers a resolver (dxvkSetForeignObjectResolver).
   * The context entry points then give it every object whose vtable lies outside this module, and
   * use the DXVK object it returns. When it returns none, or an object that is not DXVK's either, the
   * call gets null, as D3D11 would for an object it does not know.
   *
   * With no resolver registered, nothing is checked and every object is used as it is.
   */

  /** Returns the DXVK object a foreign one stands for, without a reference, or null for none. */
  typedef IUnknown* (__stdcall *PFN_dxvkResolveForeignObject)(IUnknown* pObject);

  extern std::atomic<PFN_dxvkResolveForeignObject> g_foreignResolver;
  extern uintptr_t g_ownImageBegin;
  extern uintptr_t g_ownImageEnd;

  /** The DXVK object for a foreign one, as the comment above describes. Logs the first few. */
  IUnknown* ResolveForeignObject(PFN_dxvkResolveForeignObject resolver, IUnknown* pObject);

  /** Whether pObject's vtable is in this module, so it is DXVK's. Every object is, when the module's range is unknown. */
  inline bool IsOwnD3D11Object(const void* pObject) {
    if (unlikely(!g_ownImageEnd))
      return true;
    const auto vtable = *static_cast<const uintptr_t*>(pObject);
    return vtable >= g_ownImageBegin && vtable < g_ownImageEnd;
  }

  /** pObject, or the DXVK object it stands for when it is foreign and a resolver is registered. */
  template<typename T>
  T* ResolveForeign(T* pObject) {
    if (likely(!pObject))
      return pObject;
    const auto resolver = g_foreignResolver.load(std::memory_order_relaxed);
    if (likely(!resolver || IsOwnD3D11Object(pObject)))
      return pObject;
    return static_cast<T*>(ResolveForeignObject(resolver, static_cast<IUnknown*>(pObject)));
  }

  /**
   * An entry point's object array with any foreign object resolved. Points at the caller's array
   * unless one needs resolving, then at a copy. A count above N (an invalid call, or a KEEP value)
   * leaves the array as it is, for the entry point's own validation.
   */
  template<typename T, uint32_t N>
  class D3D11ForeignArray {

  public:

    D3D11ForeignArray(T* const* ppObjects, UINT count)
    : m_objects(ppObjects) {
      if (likely(!ppObjects || count > N))
        return;
      const auto resolver = g_foreignResolver.load(std::memory_order_relaxed);
      if (likely(!resolver))
        return;
      for (uint32_t i = 0; i < count; i++) {
        if (likely(!ppObjects[i] || IsOwnD3D11Object(ppObjects[i])))
          continue;
        for (uint32_t j = 0; j < count; j++) {
          m_copy[j] = j < i ? ppObjects[j]
            : static_cast<T*>(ResolveForeign(ppObjects[j]));
        }
        m_objects = m_copy;
        return;
      }
    }

    T* const* get() const {
      return m_objects;
    }

  private:

    T* const* m_objects;
    T*        m_copy[N];

  };

}

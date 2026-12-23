#ifndef REACH_UWP_OBJECTS_H
#define REACH_UWP_OBJECTS_H

#include <windows.h>
#include <objidl.h>

#include <atomic>

template <class... arguments>
static HRESULT reach_uwp_call(void *object, int32_t slot, arguments... values)
{
    typedef HRESULT(STDMETHODCALLTYPE * method)(void *, arguments...);
    return (*static_cast<method **>(object))[slot](object, values...);
}

static inline void reach_uwp_release(void **object)
{
    if (*object != nullptr)
    {
        static_cast<IUnknown *>(*object)->Release();
        *object = nullptr;
    }
}

struct reach_uwp_receiver : IUnknown
{
    explicit reach_uwp_receiver(const IID &interface_id) : interface_id(interface_id)
    {
        (void)CoCreateFreeThreadedMarshaler(this, &marshaler);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID requested, void **out_object) override
    {
        if (requested == IID_IUnknown || requested == interface_id ||
            requested == __uuidof(IAgileObject))
        {
            *out_object = this;
            AddRef();
            return S_OK;
        }
        if (requested == IID_IMarshal && marshaler != nullptr)
        {
            return marshaler->QueryInterface(requested, out_object);
        }
        *out_object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++references;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        return --references;
    }

  private:
    IID interface_id;
    IUnknown *marshaler = nullptr;
    std::atomic<ULONG> references{1};
};

#endif

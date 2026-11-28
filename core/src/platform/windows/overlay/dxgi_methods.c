#define CINTERFACE
#include <dxgi.h>

// Use the Windows SDK declarations for the two inherited COM method slots.
void mp_dxgi_methods(IDXGISwapChain* chain, void** present, void** resize)
{
    *present = (void*)chain->lpVtbl->Present;
    *resize = (void*)chain->lpVtbl->ResizeBuffers;
}
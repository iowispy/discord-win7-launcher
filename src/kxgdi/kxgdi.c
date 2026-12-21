#include <windows.h>

#pragma comment(linker, "/EXPORT:BitBlt=GDI32.BitBlt")
#pragma comment(linker, "/EXPORT:CreateCompatibleDC=GDI32.CreateCompatibleDC")
#pragma comment(linker, "/EXPORT:CreateDCA=GDI32.CreateDCA")
#pragma comment(linker, "/EXPORT:CreateDIBSection=GDI32.CreateDIBSection")
#pragma comment(linker, "/EXPORT:D3DKMTCloseAdapter=GDI32.D3DKMTCloseAdapter")
#pragma comment(linker, "/EXPORT:D3DKMTQueryAdapterInfo=GDI32.D3DKMTQueryAdapterInfo")
#pragma comment(linker, "/EXPORT:D3DKMTSetProcessSchedulingPriorityClass=GDI32.D3DKMTSetProcessSchedulingPriorityClass")
#pragma comment(linker, "/EXPORT:DeleteDC=GDI32.DeleteDC")
#pragma comment(linker, "/EXPORT:DeleteObject=GDI32.DeleteObject")
#pragma comment(linker, "/EXPORT:GetClipBox=GDI32.GetClipBox")
#pragma comment(linker, "/EXPORT:GetCurrentObject=GDI32.GetCurrentObject")
#pragma comment(linker, "/EXPORT:GetObjectW=GDI32.GetObjectW")
#pragma comment(linker, "/EXPORT:GetPixel=GDI32.GetPixel")
#pragma comment(linker, "/EXPORT:SelectObject=GDI32.SelectObject")
#pragma comment(linker, "/EXPORT:SetPixel=GDI32.SetPixel")

typedef struct _D3DKMT_OPENADAPTERFROMLUID_MIN {
    LUID AdapterLuid;
    UINT hAdapter;
} D3DKMT_OPENADAPTERFROMLUID_MIN;

__declspec(dllexport) LONG WINAPI D3DKMTOpenAdapterFromLuid(D3DKMT_OPENADAPTERFROMLUID_MIN *pData) {
    if (pData) {
        pData->hAdapter = 0;
    }
    return (LONG)0xC00000BB; /* STATUS_NOT_SUPPORTED */
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
    return TRUE;
}

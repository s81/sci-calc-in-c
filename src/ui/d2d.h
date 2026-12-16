#pragma once
// The parts of Direct2D and DirectWrite that sci-calc calls, declared by hand
// because tcc-win ships no headers for them. Unused vtable slots are padding;
// each static_assert pins a method to its slot in the Windows SDK interface.
// Methods that return structures by value are deliberately not declared.

#include <stddef.h>
#include <windows.h>

#define D2DERR_RECREATE_TARGET ((HRESULT)0x8899000CL)

typedef struct { float r, g, b, a; } D2dColor;
typedef struct { float x, y; } D2dPoint;
typedef struct { float left, top, right, bottom; } D2dRect;
typedef struct { UINT32 width, height; } D2dSize;

typedef struct {
    int type, format, alpha_mode;
    float dpi_x, dpi_y;
    int usage, min_level;
} D2dTargetProperties;

typedef struct {
    HWND window;
    D2dSize size;
    int present_options;
} D2dWindowProperties;

typedef struct D2dFactory D2dFactory;
typedef struct D2dTarget D2dTarget;
typedef struct D2dBrush D2dBrush;
typedef struct DwFactory DwFactory;
typedef struct DwFormat DwFormat;

typedef struct {
    void *unused0[2];
    ULONG(__stdcall *Release)(D2dFactory *);
    void *unused1[11];
    HRESULT(__stdcall *CreateHwndRenderTarget)(D2dFactory *, const D2dTargetProperties *,
                                               const D2dWindowProperties *, D2dTarget **);
} D2dFactoryVtbl;

typedef struct {
    void *unused0[2];
    ULONG(__stdcall *Release)(D2dTarget *);
    void *unused1[5];
    HRESULT(__stdcall *CreateSolidColorBrush)(D2dTarget *, const D2dColor *, const void *properties,
                                              D2dBrush **);
    void *unused2[6];
    void(__stdcall *DrawLine)(D2dTarget *, D2dPoint, D2dPoint, D2dBrush *, float width, void *style);
    void *unused3[11];
    void(__stdcall *DrawText)(D2dTarget *, const WCHAR *, UINT32 length, DwFormat *, const D2dRect *,
                              D2dBrush *, int options, int measuring);
    void *unused4[19];
    void(__stdcall *Clear)(D2dTarget *, const D2dColor *);
    void(__stdcall *BeginDraw)(D2dTarget *);
    HRESULT(__stdcall *EndDraw)(D2dTarget *, void *tag1, void *tag2);
    void *unused5[8];
    HRESULT(__stdcall *Resize)(D2dTarget *, const D2dSize *);
} D2dTargetVtbl;

typedef struct {
    void *unused0[2];
    ULONG(__stdcall *Release)(D2dBrush *);
    void *unused1[5];
    void(__stdcall *SetColor)(D2dBrush *, const D2dColor *);
} D2dBrushVtbl;

typedef struct {
    void *unused0[2];
    ULONG(__stdcall *Release)(DwFactory *);
    void *unused1[12];
    HRESULT(__stdcall *CreateTextFormat)(DwFactory *, const WCHAR *family, void *collection,
                                         int weight, int style, int stretch, float size,
                                         const WCHAR *locale, DwFormat **);
} DwFactoryVtbl;

typedef struct {
    void *unused0[2];
    ULONG(__stdcall *Release)(DwFormat *);
} DwFormatVtbl;

struct D2dFactory { const D2dFactoryVtbl *v; };
struct D2dTarget { const D2dTargetVtbl *v; };
struct D2dBrush { const D2dBrushVtbl *v; };
struct DwFactory { const DwFactoryVtbl *v; };
struct DwFormat { const DwFormatVtbl *v; };

#define D2D_SLOT(type, method, slot) \
    static_assert(offsetof(type, method) == (slot) * sizeof(void *), #type "." #method)

D2D_SLOT(D2dFactoryVtbl, Release, 2);
D2D_SLOT(D2dFactoryVtbl, CreateHwndRenderTarget, 14);
D2D_SLOT(D2dTargetVtbl, Release, 2);
D2D_SLOT(D2dTargetVtbl, CreateSolidColorBrush, 8);
D2D_SLOT(D2dTargetVtbl, DrawLine, 15);
D2D_SLOT(D2dTargetVtbl, DrawText, 27);
D2D_SLOT(D2dTargetVtbl, Clear, 47);
D2D_SLOT(D2dTargetVtbl, BeginDraw, 48);
D2D_SLOT(D2dTargetVtbl, EndDraw, 49);
D2D_SLOT(D2dTargetVtbl, Resize, 58);
D2D_SLOT(D2dBrushVtbl, Release, 2);
D2D_SLOT(D2dBrushVtbl, SetColor, 8);
D2D_SLOT(DwFactoryVtbl, Release, 2);
D2D_SLOT(DwFactoryVtbl, CreateTextFormat, 15);
D2D_SLOT(DwFormatVtbl, Release, 2);

HRESULT WINAPI D2D1CreateFactory(int type, const GUID *iid, const void *options, void **factory);
HRESULT WINAPI DWriteCreateFactory(int type, const GUID *iid, void **factory);

static const GUID IID_D2D_FACTORY = {0x06152247, 0x6f50, 0x465a,
                                     {0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07}};
static const GUID IID_DW_FACTORY = {0xb859ee5a, 0xd838, 0x4b5b,
                                    {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

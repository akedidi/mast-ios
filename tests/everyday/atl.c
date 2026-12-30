// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/everyday/atl.c: atl.dll with a control of the test's own: made by its class, by its name and by a window's title, attached, active, moved,
// with its events, in a dialog, and let go; the ambient properties; interfaces for other threads; and the rest. No window is shown.

#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <ole2.h>
#include <olectl.h>
#include <exdisp.h>
#include <stdio.h>

static int checks, bad;
#define CHECK(x) (checks++, (x) ? (void)0 : (void)(printf("FAIL line %d: %s\n", __LINE__, #x), bad++))

static const GUID NOTHING;
DEFINE_GUID(CONTROL_CLASS, 0x5A1D0F11, 0x3C70, 0x4C1B, 0x9A, 0x52, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66);
DEFINE_GUID(OUR_EVENTS, 0x5A1D0F12, 0x3C70, 0x4C1B, 0x9A, 0x52, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66);
DEFINE_GUID(OUR_LIBRARY, 0x5A1D0F13, 0x3C70, 0x4C1B, 0x9A, 0x52, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66);
DEFINE_GUID(OUR_MAIN, 0x5A1D0F14, 0x3C70, 0x4C1B, 0x9A, 0x52, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66);

#define ATL(r, n, ...) typedef r(WINAPI *n##_t)(__VA_ARGS__); static n##_t n
ATL(BOOL, AtlAxWinInit, void);
ATL(HRESULT, AtlAxCreateControl, LPCOLESTR, HWND, IStream *, IUnknown **);
ATL(HRESULT, AtlAxCreateControlEx, LPCOLESTR, HWND, IStream *, IUnknown **, IUnknown **, REFIID, IUnknown *);
ATL(HRESULT, AtlAxAttachControl, IUnknown *, HWND, IUnknown **);
ATL(HRESULT, AtlAxGetHost, HWND, IUnknown **);
ATL(HRESULT, AtlAxGetControl, HWND, IUnknown **);
ATL(HWND, AtlAxCreateDialogW, HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
ATL(HWND, AtlAxCreateDialogA, HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
ATL(INT_PTR, AtlAxDialogBoxW, HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
ATL(HRESULT, AtlAdvise, IUnknown *, IUnknown *, REFIID, DWORD *);
ATL(HRESULT, AtlUnadvise, IUnknown *, REFIID, DWORD);
ATL(HRESULT, AtlMarshalPtrInProc, IUnknown *, REFIID, IStream **);
ATL(HRESULT, AtlUnmarshalPtr, IStream *, REFIID, IUnknown **);
ATL(HRESULT, AtlFreeMarshalStream, IStream *);
ATL(HRESULT, AtlGetObjectSourceInterface, IUnknown *, GUID *, IID *, unsigned short *, unsigned short *);
ATL(HDC, AtlCreateTargetDC, HDC, DVTARGETDEVICE *);
ATL(void, AtlHiMetricToPixel, const SIZEL *, SIZEL *);
ATL(void, AtlPixelToHiMetric, const SIZEL *, SIZEL *);
ATL(BOOL, AtlWaitWithMessageLoop, HANDLE);

// The control. One object at a time is enough: all of its interfaces count together.
static LONG held;
static DWORD misc = OLEMISC_ACTIVATEWHENVISIBLE | OLEMISC_INSIDEOUT | OLEMISC_SETCLIENTSITEFIRST;
static IOleClientSite *site;
static IOleInPlaceSite *in_site;
static HWND own, frame_window;
static RECT placed, clipped;
static SIZEL extent;
static int news, loads, closes, verbs, sited, factory_makes, fails, focused;
static LONG last_verb;
static IUnknown *sink;
static ITypeInfo *type;
static BOOL has_info;
static HRESULT ask(REFIID i, void **to);
#define UNKNOWN(n, T) \
    static HRESULT STDMETHODCALLTYPE n##_query(T *t, REFIID i, void **to) { (void)t; return ask(i, to); } \
    static ULONG STDMETHODCALLTYPE n##_hold(T *t) { (void)t; return ++held; } \
    static ULONG STDMETHODCALLTYPE n##_let(T *t) { (void)t; return --held; }

UNKNOWN(ole, IOleObject)
static HRESULT STDMETHODCALLTYPE ole_site(IOleObject *t, IOleClientSite *s) { (void)t; if (s) IOleClientSite_AddRef(s); if (site) IOleClientSite_Release(site); site = s; return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_get_site(IOleObject *t, IOleClientSite **s) { (void)t; *s = site; if (site) IOleClientSite_AddRef(site); return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_names(IOleObject *t, LPCOLESTR a, LPCOLESTR b) { (void)t, (void)a, (void)b; return S_OK; }
static void inactive(void) {
    if (own) DestroyWindow(own), own = NULL;
    if (in_site) { IOleInPlaceSite *s = in_site; in_site = NULL; CHECK(IOleInPlaceSite_OnInPlaceDeactivate(s) == S_OK); IOleInPlaceSite_Release(s); }
}
static HRESULT STDMETHODCALLTYPE ole_close(IOleObject *t, DWORD how) { (void)t; CHECK(how == OLECLOSE_NOSAVE); closes++; inactive(); return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_set_moniker(IOleObject *t, DWORD w, IMoniker *m) { (void)t, (void)w, (void)m; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_moniker(IOleObject *t, DWORD a, DWORD w, IMoniker **m) { (void)t, (void)a, (void)w, (void)m; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_from(IOleObject *t, IDataObject *d, BOOL c, DWORD r) { (void)t, (void)d, (void)c, (void)r; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_clip(IOleObject *t, DWORD r, IDataObject **d) { (void)t, (void)r, (void)d; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_verb(IOleObject *t, LONG verb, MSG *m, IOleClientSite *s, LONG index, HWND parent, const RECT *r) {
    (void)t;
    last_verb = verb, verbs++;
    CHECK(!m && s && !index && parent && r);
    if (fails) return E_ACCESSDENIED;
    if (in_site) return S_OK;
    CHECK(IOleClientSite_QueryInterface(s, &IID_IOleInPlaceSite, (void **)&in_site) == S_OK);
    CHECK(IOleInPlaceSite_CanInPlaceActivate(in_site) == S_OK && IOleInPlaceSite_OnInPlaceActivate(in_site) == S_OK);
    HWND h = NULL;
    CHECK(IOleInPlaceSite_GetWindow(in_site, &h) == S_OK && h == parent);
    IOleInPlaceFrame *frame = NULL;
    IOleInPlaceUIWindow *document = (void *)1;
    OLEINPLACEFRAMEINFO n = {sizeof n, TRUE, NULL, (HACCEL)1, 7};
    RECT border = {9, 9, 9, 9};
    CHECK(IOleInPlaceSite_GetWindowContext(in_site, &frame, &document, &placed, &clipped, &n) == S_OK && frame && !document);
    CHECK(n.cb == sizeof n && !n.fMDIApp && n.hwndFrame == h && !n.haccel && !n.cAccelEntries && EqualRect(&placed, r) && EqualRect(&clipped, r));
    CHECK(IOleInPlaceFrame_GetWindow(frame, &frame_window) == S_OK && frame_window == h && IOleInPlaceFrame_GetBorder(frame, &border) == S_OK && EqualRect(&border, r));
    CHECK(IOleInPlaceFrame_RequestBorderSpace(frame, &border) == INPLACE_E_NOTOOLSPACE && IOleInPlaceFrame_SetBorderSpace(frame, NULL) == S_OK);
    CHECK(IOleInPlaceFrame_SetStatusText(frame, L"Ready") == S_OK && IOleInPlaceFrame_EnableModeless(frame, TRUE) == S_OK && IOleInPlaceFrame_SetMenu(frame, NULL, NULL, h) == S_OK);
    MSG key = {.message = WM_KEYDOWN};
    CHECK(IOleInPlaceFrame_TranslateAccelerator(frame, &key, 1) == S_FALSE && IOleInPlaceFrame_SetActiveObject(frame, NULL, NULL) == S_OK);
    IOleInPlaceFrame_Release(frame);
    SIZE by = {3, 4};
    CHECK(IOleInPlaceSite_Scroll(in_site, by) == E_NOTIMPL && IOleInPlaceSite_OnUIDeactivate(in_site, FALSE) == S_OK);
    own = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, placed.left, placed.top, placed.right - placed.left, placed.bottom - placed.top, h, NULL, NULL, NULL);
    CHECK(own != NULL);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE ole_verbs(IOleObject *t, IEnumOLEVERB **e) { (void)t, (void)e; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_none(IOleObject *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_class(IOleObject *t, CLSID *c) { (void)t; *c = CONTROL_CLASS; return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_type(IOleObject *t, DWORD f, LPOLESTR *s) { (void)t, (void)f, (void)s; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_extent(IOleObject *t, DWORD a, SIZEL *s) { (void)t; CHECK(a == DVASPECT_CONTENT); extent = *s; return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_get_extent(IOleObject *t, DWORD a, SIZEL *s) { (void)t, (void)a; *s = extent; return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_advise(IOleObject *t, IAdviseSink *s, DWORD *c) { (void)t, (void)s, (void)c; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_unadvise(IOleObject *t, DWORD c) { (void)t, (void)c; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_enum(IOleObject *t, IEnumSTATDATA **e) { (void)t, (void)e; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ole_misc(IOleObject *t, DWORD a, DWORD *m) { (void)t, (void)a; *m = misc; return S_OK; }
static HRESULT STDMETHODCALLTYPE ole_colors(IOleObject *t, LOGPALETTE *p) { (void)t, (void)p; return E_NOTIMPL; }
static IOleObjectVtbl ole_table = {ole_query, ole_hold, ole_let, ole_site, ole_get_site, ole_names, ole_close, ole_set_moniker, ole_moniker, ole_from, ole_clip, ole_verb, ole_verbs,
    ole_none, ole_none, ole_class, ole_type, ole_extent, ole_get_extent, ole_advise, ole_unadvise, ole_enum, ole_misc, ole_colors};
static IOleObject ole = {&ole_table};

UNKNOWN(at, IOleInPlaceObject)
static HRESULT STDMETHODCALLTYPE at_window(IOleInPlaceObject *t, HWND *h) { (void)t; focused++; *h = own; return S_OK; }
static HRESULT STDMETHODCALLTYPE at_help(IOleInPlaceObject *t, BOOL b) { (void)t, (void)b; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE at_end(IOleInPlaceObject *t) { (void)t; inactive(); return S_OK; }
static HRESULT STDMETHODCALLTYPE at_fine(IOleInPlaceObject *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE at_place(IOleInPlaceObject *t, const RECT *p, const RECT *c) {
    (void)t;
    placed = *p, clipped = *c;
    if (own) MoveWindow(own, p->left, p->top, p->right - p->left, p->bottom - p->top, FALSE);
    // One that asks for another place while it gets one doesn't go round forever.
    if (in_site) CHECK(IOleInPlaceSite_OnPosRectChange(in_site, p) == S_OK);
    return S_OK;
}
static IOleInPlaceObjectVtbl at_table = {at_query, at_hold, at_let, at_window, at_help, at_end, at_fine, at_place, at_fine};
static IOleInPlaceObject at = {&at_table};

UNKNOWN(keep, IPersistStreamInit)
static HRESULT STDMETHODCALLTYPE keep_class(IPersistStreamInit *t, CLSID *c) { (void)t; *c = CONTROL_CLASS; return S_OK; }
static HRESULT STDMETHODCALLTYPE keep_dirty(IPersistStreamInit *t) { (void)t; return S_FALSE; }
static HRESULT STDMETHODCALLTYPE keep_load(IPersistStreamInit *t, IStream *s) { (void)t; char b[4] = ""; ULONG n; CHECK(IStream_Read(s, b, 4, &n) == S_OK && n == 4 && !memcmp(b, "abc", 4)); loads++; return S_OK; }
static HRESULT STDMETHODCALLTYPE keep_save(IPersistStreamInit *t, IStream *s, BOOL c) { (void)t, (void)s, (void)c; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE keep_size(IPersistStreamInit *t, ULARGE_INTEGER *n) { (void)t, (void)n; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE keep_new(IPersistStreamInit *t) { (void)t; CHECK(!!site == !!(misc & OLEMISC_SETCLIENTSITEFIRST)); news++; return S_OK; }
static IPersistStreamInitVtbl keep_table = {keep_query, keep_hold, keep_let, keep_class, keep_dirty, keep_load, keep_save, keep_size, keep_new};
static IPersistStreamInit keep = {&keep_table};

UNKNOWN(with, IObjectWithSite)
static HRESULT STDMETHODCALLTYPE with_set(IObjectWithSite *t, IUnknown *s) { (void)t; sited += s ? 1 : -1; return S_OK; }
static HRESULT STDMETHODCALLTYPE with_get(IObjectWithSite *t, REFIID i, void **to) { (void)t, (void)i; *to = NULL; return E_FAIL; }
static IObjectWithSiteVtbl with_table = {with_query, with_hold, with_let, with_set, with_get};
static IObjectWithSite with = {&with_table};

UNKNOWN(point, IConnectionPoint)
static HRESULT STDMETHODCALLTYPE point_iid(IConnectionPoint *t, IID *i) { (void)t; *i = OUR_EVENTS; return S_OK; }
static HRESULT STDMETHODCALLTYPE point_of(IConnectionPoint *t, IConnectionPointContainer **c) { (void)t, (void)c; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE point_on(IConnectionPoint *t, IUnknown *s, DWORD *c) { (void)t; if (sink) return CONNECT_E_ADVISELIMIT; IUnknown_AddRef(s), sink = s, *c = 77; return S_OK; }
static HRESULT STDMETHODCALLTYPE point_off(IConnectionPoint *t, DWORD c) { (void)t; if (c != 77 || !sink) return CONNECT_E_NOCONNECTION; IUnknown_Release(sink), sink = NULL; return S_OK; }
static HRESULT STDMETHODCALLTYPE point_all(IConnectionPoint *t, IEnumConnections **e) { (void)t, (void)e; return E_NOTIMPL; }
static IConnectionPointVtbl point_table = {point_query, point_hold, point_let, point_iid, point_of, point_on, point_off, point_all};
static IConnectionPoint point = {&point_table};

UNKNOWN(points, IConnectionPointContainer)
static HRESULT STDMETHODCALLTYPE points_all(IConnectionPointContainer *t, IEnumConnectionPoints **e) { (void)t, (void)e; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE points_find(IConnectionPointContainer *t, REFIID i, IConnectionPoint **p) {
    (void)t;
    *p = NULL;
    if (!IsEqualIID(i, &OUR_EVENTS)) return CONNECT_E_NOCONNECTION;
    held++, *p = &point;
    return S_OK;
}
static IConnectionPointContainerVtbl points_table = {points_query, points_hold, points_let, points_all, points_find};
static IConnectionPointContainer points = {&points_table};

UNKNOWN(info, IProvideClassInfo2)
static HRESULT STDMETHODCALLTYPE info_class(IProvideClassInfo2 *t, ITypeInfo **i) { (void)t, (void)i; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE info_guid(IProvideClassInfo2 *t, DWORD k, GUID *g) { (void)t; CHECK(k == GUIDKIND_DEFAULT_SOURCE_DISP_IID); *g = IID_IStream; return S_OK; }
static IProvideClassInfo2Vtbl info_table = {info_query, info_hold, info_let, info_class, info_guid};
static IProvideClassInfo2 info = {&info_table};

UNKNOWN(disp, IDispatch)
static HRESULT STDMETHODCALLTYPE disp_count(IDispatch *t, UINT *n) { (void)t; *n = 1; return S_OK; }
static HRESULT STDMETHODCALLTYPE disp_info(IDispatch *t, UINT i, LCID l, ITypeInfo **to) { (void)t, (void)i, (void)l; *to = type; ITypeInfo_AddRef(type); return S_OK; }
static HRESULT STDMETHODCALLTYPE disp_names(IDispatch *t, REFIID i, LPOLESTR *n, UINT c, LCID l, DISPID *to) { (void)t, (void)i, (void)n, (void)c, (void)l, (void)to; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE disp_invoke(IDispatch *t, DISPID d, REFIID i, LCID l, WORD f, DISPPARAMS *p, VARIANT *r, EXCEPINFO *e, UINT *a) { (void)t, (void)d, (void)i, (void)l, (void)f, (void)p, (void)r, (void)e, (void)a; return E_NOTIMPL; }
static IDispatchVtbl disp_table = {disp_query, disp_hold, disp_let, disp_count, disp_info, disp_names, disp_invoke};
static IDispatch disp = {&disp_table};

static HRESULT ask(REFIID i, void **to) {
    *to = NULL;
    if (IsEqualIID(i, &IID_IUnknown) || IsEqualIID(i, &IID_IOleObject)) *to = &ole;
    else if (IsEqualIID(i, &IID_IOleInPlaceObject) || IsEqualIID(i, &IID_IOleWindow)) *to = &at;
    else if (IsEqualIID(i, &IID_IPersistStreamInit) || IsEqualIID(i, &IID_IPersist)) *to = &keep;
    else if (IsEqualIID(i, &IID_IObjectWithSite)) *to = &with;
    else if (IsEqualIID(i, &IID_IConnectionPointContainer)) *to = &points;
    else if (IsEqualIID(i, &IID_IDispatch) && type) *to = &disp;
    else if (IsEqualIID(i, &IID_IProvideClassInfo2) && has_info) *to = &info;
    else return E_NOINTERFACE;
    held++;
    return S_OK;
}

// Its class, and a sink that only counts.
static HRESULT STDMETHODCALLTYPE make_query(IClassFactory *t, REFIID i, void **to) { if (!IsEqualIID(i, &IID_IUnknown) && !IsEqualIID(i, &IID_IClassFactory)) { *to = NULL; return E_NOINTERFACE; } *to = t; return S_OK; }
static ULONG STDMETHODCALLTYPE make_count(IClassFactory *t) { (void)t; return 2; }
static HRESULT STDMETHODCALLTYPE make_one(IClassFactory *t, IUnknown *o, REFIID i, void **to) { (void)t; CHECK(!o); factory_makes++; return ask(i, to); }
static HRESULT STDMETHODCALLTYPE make_lock(IClassFactory *t, BOOL b) { (void)t, (void)b; return S_OK; }
static IClassFactoryVtbl make_table = {make_query, make_count, make_count, make_one, make_lock};
static IClassFactory factory = {&make_table};
static LONG ears_held = 1;
static HRESULT STDMETHODCALLTYPE ears_query(IUnknown *t, REFIID i, void **to) { *to = NULL; if (!IsEqualIID(i, &IID_IUnknown) && !IsEqualIID(i, &OUR_EVENTS)) return E_NOINTERFACE; *to = t, ears_held++; return S_OK; }
static ULONG STDMETHODCALLTYPE ears_hold(IUnknown *t) { (void)t; return InterlockedIncrement(&ears_held); }
static ULONG STDMETHODCALLTYPE ears_let(IUnknown *t) { (void)t; return InterlockedDecrement(&ears_held); }
static IUnknownVtbl ears_table = {ears_query, ears_hold, ears_let};
static IUnknown ears = {&ears_table};

static HWND parent;
static const WCHAR *NAME = L"{5A1D0F11-3C70-4C1B-9A52-112233445566}";
static HWND host(const WCHAR *title, int w, int h) { return CreateWindowExW(0, L"AtlAxWin", title, WS_CHILD | WS_VISIBLE, 5, 6, w, h, parent, NULL, GetModuleHandleW(NULL), NULL); }

static void ambient(IUnknown *u) {
    IDispatch *d = NULL;
    VARIANT v;
    DISPPARAMS none = {0};
    CHECK(IUnknown_QueryInterface(u, &IID_IDispatch, (void **)&d) == S_OK && d);
    if (!d) return;
#define GET(id) (VariantInit(&v), IDispatch_Invoke(d, id, &NOTHING, 0, DISPATCH_PROPERTYGET, &none, &v, NULL, NULL))
    CHECK(GET(DISPID_AMBIENT_USERMODE) == S_OK && v.vt == VT_BOOL && v.boolVal == VARIANT_TRUE);
    CHECK(GET(DISPID_AMBIENT_UIDEAD) == S_OK && v.vt == VT_BOOL && !v.boolVal);
    CHECK(GET(DISPID_AMBIENT_LOCALEID) == S_OK && v.vt == VT_I4 && (LCID)v.lVal == GetUserDefaultLCID());
    CHECK(GET(DISPID_AMBIENT_BACKCOLOR) == S_OK && v.vt == VT_I4 && v.lVal == (LONG)0x80000005);
    CHECK(GET(12345) == DISP_E_MEMBERNOTFOUND);
    CHECK(IDispatch_Invoke(d, DISPID_AMBIENT_USERMODE, &NOTHING, 0, DISPATCH_PROPERTYPUT, &none, &v, NULL, NULL) == DISP_E_MEMBERNOTFOUND);
    IDispatch_Release(d);
    IOleControlSite *c = NULL;
    CHECK(IUnknown_QueryInterface(u, &IID_IOleControlSite, (void **)&c) == S_OK && c);
    if (!c) return;
    POINTL metric = {2540, 5080};
    POINTF own_units = {0, 0};
    HDC dc = GetDC(NULL);
    int dots = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(NULL, dc);
    CHECK(IOleControlSite_TransformCoords(c, &metric, &own_units, XFORMCOORDS_POSITION | XFORMCOORDS_HIMETRICTOCONTAINER) == S_OK && own_units.x == dots && own_units.y == 2 * dots);
    metric.x = metric.y = 0;
    CHECK(IOleControlSite_TransformCoords(c, &metric, &own_units, XFORMCOORDS_POSITION | XFORMCOORDS_CONTAINERTOHIMETRIC) == S_OK && metric.x == 2540 && metric.y == 5080);
    MSG key = {0};
    IDispatch *more = (void *)1;
    CHECK(IOleControlSite_OnControlInfoChanged(c) == S_OK && IOleControlSite_OnFocus(c, TRUE) == S_OK && IOleControlSite_TranslateAccelerator(c, &key, 0) == S_FALSE);
    CHECK(IOleControlSite_GetExtendedControl(c, &more) == E_NOTIMPL && !more);
    IOleControlSite_Release(c);
}

static void hosting(void) {
    IUnknown *a = (void *)1, *b = NULL, *u = NULL;
    HWND h = host(L"", 200, 100);
    CHECK(h != NULL && AtlAxGetControl(h, &a) == E_FAIL && !a);
    CHECK(AtlAxGetHost(h, &b) == S_OK && b), b ? IUnknown_Release(b) : 0;
    CHECK(AtlAxGetHost(NULL, &b) == E_FAIL && !b && AtlAxGetHost(parent, &b) == E_FAIL && AtlAxGetControl(h, NULL) == E_POINTER);
    // By its class, with a sink.
    CHECK(AtlAxCreateControlEx(NAME, h, NULL, &b, &u, &OUR_EVENTS, &ears) == S_OK && b && u == (IUnknown *)&ole && factory_makes == 1 && news == 1 && !loads && sited == 1);
    CHECK(sink == &ears && ears_held == 2 && in_site && last_verb == OLEIVERB_INPLACEACTIVATE && own && GetParent(own) == h && GetParent(h) == parent);
    CHECK(placed.right == 200 && placed.bottom == 100 && !placed.left && !placed.top);
    SIZEL s = {200, 100}, m;
    AtlPixelToHiMetric(&s, &m);
    CHECK(extent.cx == m.cx && extent.cy == m.cy);
    IUnknown *c = NULL, *d = NULL;
    CHECK(AtlAxGetControl(h, &c) == S_OK && c == u && AtlAxGetHost(h, &d) == S_OK && d == b);
    if (c) IUnknown_Release(c);
    if (d) IUnknown_Release(d);
    c = d = NULL;
    IOleInPlaceFrame *frame = NULL;
    CHECK(IUnknown_QueryInterface(b, &IID_IOleInPlaceFrame, (void **)&frame) == S_OK && frame && IOleInPlaceFrame_QueryInterface(frame, &IID_IUnknown, (void **)&c) == S_OK && c == b);
    if (frame) IOleInPlaceFrame_Release(frame);
    if (c) IUnknown_Release(c);
    CHECK(IUnknown_QueryInterface(b, &IID_IStream, (void **)&c) == E_NOINTERFACE && !c);
    ambient(b);
    // Its size follows the window's, and it gets the focus.
    CHECK(MoveWindow(h, 0, 0, 320, 240, FALSE) && placed.right == 320 && placed.bottom == 240);
    RECT r;
    CHECK(GetClientRect(own, &r) && r.right == 320 && r.bottom == 240);
    int before = focused;
    SendMessageW(h, WM_SETFOCUS, 0, 0);
    CHECK(focused == before + 1 && last_verb == OLEIVERB_UIACTIVATE);
    // Another in its place: the first one goes, the host is the same.
    CHECK(AtlAxCreateControl(NAME, h, NULL, &d) == S_OK && d == b && closes == 1 && !sink && ears_held == 1 && factory_makes == 2 && sited == 1 && in_site);
    if (d) IUnknown_Release(d);
    if (u) IUnknown_Release(u);
    // The window's end is the control's. Our reference is the host's last.
    CHECK(DestroyWindow(h) && closes == 2 && !site && !in_site && !own && !sited && held == 0);
    CHECK(AtlAxGetHost(h, &d) == E_FAIL && !d);
    IOleWindow *w = NULL;
    CHECK(IUnknown_QueryInterface(b, &IID_IOleWindow, (void **)&w) == S_OK && w);
    HWND gone = (HWND)1;
    CHECK(w && IOleWindow_GetWindow(w, &gone) == E_FAIL && !gone);
    if (w) IOleWindow_Release(w);
    CHECK(IUnknown_Release(b) == 0);

    // By the window's title, the class and the name, and one that isn't there.
    news = factory_makes = 0;
    h = host(NAME, 50, 60);
    CHECK(h && factory_makes == 1 && news == 1 && placed.right == 50 && placed.bottom == 60 && in_site), DestroyWindow(h);
    CHECK(held == 0 && !site);
    h = host(L"Mast.TestControl", 50, 60);
    CHECK(h && factory_makes == 2 && in_site), DestroyWindow(h);
    h = CreateWindowExA(0, "AtlAxWin", "Mast.TestControl.1", WS_CHILD, 0, 0, 10, 10, parent, NULL, NULL, NULL);
    CHECK(h && factory_makes == 3), DestroyWindow(h);
    CHECK(!host(L"No.Such.Control", 50, 60) && !host(L"{5A1D0F11-0000-0000-0000-112233445566}", 50, 60) && held == 0);
    // The site comes last for a control that doesn't ask for it first; one that no one sees isn't active.
    misc = 0, news = verbs = 0;
    h = host(NAME, 50, 60), CHECK(h && news == 1 && verbs == 1 && site), DestroyWindow(h);
    misc = OLEMISC_INVISIBLEATRUNTIME;
    h = host(NAME, 50, 60), CHECK(h && news == 2 && verbs == 1 && site), DestroyWindow(h);
    misc = OLEMISC_SETCLIENTSITEFIRST;

    // In a window of another class, with its properties from a stream.
    IStream *stream = NULL;
    LARGE_INTEGER zero = {.QuadPart = 0};
    CHECK(CreateStreamOnHGlobal(NULL, TRUE, &stream) == S_OK && IStream_Write(stream, "abc", 4, NULL) == S_OK && IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL) == S_OK);
    h = CreateWindowExW(0, L"STATIC", L"Label", WS_CHILD, 0, 0, 70, 80, parent, NULL, NULL, NULL);
    news = 0;
    CHECK(AtlAxCreateControl(NAME, h, stream, NULL) == S_OK && loads == 1 && !news && placed.right == 70);
    WCHAR text[20];
    CHECK(GetWindowTextW(h, text, 20) == 5 && !lstrcmpW(text, L"Label"));
    DestroyWindow(h), IStream_Release(stream);
    CHECK(held == 0 && !site && !own);

    // One that the program made, and one that doesn't start.
    h = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 70, 80, parent, NULL, NULL, NULL);
    news = loads = 0;
    held++;
    CHECK(AtlAxAttachControl((IUnknown *)&ole, h, &b) == S_OK && b && !news && !loads && site && in_site);
    if (b) IUnknown_Release(b);
    DestroyWindow(h);
    CHECK(held == 1), held = 0;
    h = host(L"", 9, 9);
    fails = 1, a = b = (void *)1;
    CHECK(AtlAxCreateControlEx(NAME, h, NULL, &a, &b, &NOTHING, NULL) == E_ACCESSDENIED && !a && !b && held == 0 && !site && AtlAxGetControl(h, &a) == E_FAIL);
    fails = 0;
    CHECK(AtlAxCreateControlEx(NAME, h, NULL, NULL, NULL, &IID_IStream, &ears) == CONNECT_E_NOCONNECTION && held == 0 && ears_held == 1);
    DestroyWindow(h);
    CHECK(FAILED(AtlAxCreateControl(NAME, NULL, NULL, NULL)) && FAILED(AtlAxAttachControl(NULL, parent, NULL)) && FAILED(AtlAxAttachControl((IUnknown *)&ole, NULL, NULL)) && held == 0);

    // The web browser control, with an address and with a text of its own; no page is waited for.
    for (int i = 0; i < 2; i++) {
        h = host(i ? L"MSHTML:<html><body>Text</body></html>" : L"about:blank", 90, 90);
        CHECK(h != NULL && AtlAxGetControl(h, &u) == S_OK && u);
        IWebBrowser2 *browser = NULL;
        CHECK(u && IUnknown_QueryInterface(u, &IID_IWebBrowser2, (void **)&browser) == S_OK && browser);
        if (browser) IWebBrowser2_Release(browser);
        if (u) IUnknown_Release(u);
        DestroyWindow(h);
    }
}

// A dialog with a control, from a template of the program's file: here one that is put together, as the test has no resources.
static int started;
static INT_PTR CALLBACK talk(HWND h, UINT m, WPARAM w, LPARAM l) { (void)w; if (m == WM_INITDIALOG) { started++; CHECK(l == 42 && GetDlgItem(h, 7) && in_site); return TRUE; } return FALSE; }
static void dialogs(void) {
    CHECK(!AtlAxCreateDialogW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(99), parent, talk, 42) && GetLastError() == ERROR_RESOURCE_DATA_NOT_FOUND);
    CHECK(!AtlAxCreateDialogA(GetModuleHandleW(NULL), "None", parent, talk, 42));
    CHECK(AtlAxDialogBoxW(GetModuleHandleW(NULL), L"None", parent, talk, 42) == -1);
    WORD room[200] = {0}, *p = room;
    DLGTEMPLATE d = {WS_POPUP, 0, 1, 0, 0, 100, 100};
    memcpy(p, &d, 18), p += 9, p += 3;
    p = (WORD *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);
    DLGITEMTEMPLATE i = {WS_CHILD | WS_VISIBLE, 0, 0, 0, 40, 40, 7};
    memcpy(p, &i, 18), p += 9;
    lstrcpyW((WCHAR *)p, L"AtlAxWin"), p += 9;
    lstrcpyW((WCHAR *)p, NAME);
    HWND h = CreateDialogIndirectParamW(GetModuleHandleW(NULL), (DLGTEMPLATE *)room, parent, talk, 42);
    CHECK(h && started == 1 && site), DestroyWindow(h);
    CHECK(held == 0 && !site);
}

// A library with a class whose default source is OUR_EVENTS.
static void source(void) {
    WCHAR path[MAX_PATH];
    ICreateTypeLib2 *lib = NULL;
    ICreateTypeInfo *made = NULL;
    HREFTYPE ref;
    GetTempPathW(MAX_PATH, path), lstrcatW(path, L"mast-atl.tlb");
    CHECK(CreateTypeLib2(SYS_WIN64, path, &lib) == S_OK && lib);
    if (!lib) return;
    ICreateTypeLib2_SetGuid(lib, &OUR_LIBRARY), ICreateTypeLib2_SetVersion(lib, 3, 9), ICreateTypeLib2_SetName(lib, L"Ours");
    ITypeInfo *main_info = NULL, *event_info = NULL;
    CHECK(ICreateTypeLib2_CreateTypeInfo(lib, L"Main", TKIND_DISPATCH, &made) == S_OK), ICreateTypeInfo_SetGuid(made, &OUR_MAIN), ICreateTypeInfo_LayOut(made);
    ICreateTypeInfo_QueryInterface(made, &IID_ITypeInfo, (void **)&main_info), ICreateTypeInfo_Release(made);
    CHECK(ICreateTypeLib2_CreateTypeInfo(lib, L"Events", TKIND_DISPATCH, &made) == S_OK), ICreateTypeInfo_SetGuid(made, &OUR_EVENTS), ICreateTypeInfo_LayOut(made);
    ICreateTypeInfo_QueryInterface(made, &IID_ITypeInfo, (void **)&event_info), ICreateTypeInfo_Release(made);
    CHECK(ICreateTypeLib2_CreateTypeInfo(lib, L"Control", TKIND_COCLASS, &made) == S_OK), ICreateTypeInfo_SetGuid(made, &CONTROL_CLASS);
    CHECK(ICreateTypeInfo_AddRefTypeInfo(made, main_info, &ref) == S_OK && ICreateTypeInfo_AddImplType(made, 0, ref) == S_OK && ICreateTypeInfo_SetImplTypeFlags(made, 0, IMPLTYPEFLAG_FDEFAULT) == S_OK);
    CHECK(ICreateTypeInfo_AddRefTypeInfo(made, event_info, &ref) == S_OK && ICreateTypeInfo_AddImplType(made, 1, ref) == S_OK &&
        ICreateTypeInfo_SetImplTypeFlags(made, 1, IMPLTYPEFLAG_FDEFAULT | IMPLTYPEFLAG_FSOURCE) == S_OK);
    ICreateTypeInfo_LayOut(made), ICreateTypeInfo_Release(made);
    type = main_info;
    GUID g;
    IID i;
    unsigned short major = 1, minor = 1;
    CHECK(AtlGetObjectSourceInterface((IUnknown *)&ole, &g, &i, &major, &minor) == S_OK && IsEqualGUID(&g, &OUR_LIBRARY) && IsEqualIID(&i, &OUR_EVENTS) && major == 3 && minor == 9);
    has_info = TRUE;
    CHECK(AtlGetObjectSourceInterface((IUnknown *)&ole, &g, &i, &major, &minor) == S_OK && IsEqualGUID(&g, &OUR_LIBRARY) && IsEqualIID(&i, &IID_IStream) && major == 3);
    has_info = FALSE, type = NULL;
    CHECK(AtlGetObjectSourceInterface((IUnknown *)&ole, &g, &i, &major, &minor) == E_NOINTERFACE && IsEqualIID(&i, &NOTHING) && !major);
    CHECK(held == 0);
    ITypeInfo_Release(event_info), ITypeInfo_Release(main_info), ICreateTypeLib2_Release(lib);
}

// The same from a library of the test's own, as Mast makes none for 32-bit programs: what isn't asked for isn't there.
typedef struct Kind { void **table; int which; } Kind;
static int lent;
static Kind kinds[4];
static HRESULT STDMETHODCALLTYPE kind_query(Kind *t, REFIID i, void **to) { (void)i; *to = t, lent++; return S_OK; }
static ULONG STDMETHODCALLTYPE kind_hold(Kind *t) { (void)t; return ++lent; }
static ULONG STDMETHODCALLTYPE kind_let(Kind *t) { (void)t; return --lent; }
static HRESULT STDMETHODCALLTYPE kind_attr(Kind *t, TYPEATTR **a) {
    static TYPEATTR all[4];
    memset(all, 0xCC, sizeof all);
    all[1].guid = OUR_MAIN, all[2].guid = OUR_EVENTS, all[3].guid = CONTROL_CLASS, all[3].cImplTypes = 3;
    *a = &all[t->which], lent++;
    return S_OK;
}
static void STDMETHODCALLTYPE kind_attr_back(Kind *t, void *a) { (void)t, (void)a; lent--; }
static HRESULT STDMETHODCALLTYPE kind_ref(Kind *t, UINT i, HREFTYPE *r) { CHECK(t->which == 3 && i < 3); *r = 70 + i; return S_OK; }
static HRESULT STDMETHODCALLTYPE kind_flags(Kind *t, UINT i, INT *f) { CHECK(t->which == 3); *f = (INT[]){IMPLTYPEFLAG_FDEFAULT, IMPLTYPEFLAG_FSOURCE, IMPLTYPEFLAG_FDEFAULT | IMPLTYPEFLAG_FSOURCE}[i]; return S_OK; }
static HRESULT STDMETHODCALLTYPE kind_of(Kind *t, HREFTYPE r, void **to) { (void)t; CHECK(r == 72); *to = &kinds[2], lent++; return S_OK; }
static HRESULT STDMETHODCALLTYPE kind_library(Kind *t, void **to, UINT *i) { (void)t; CHECK(i != NULL); *to = &kinds[0], *i = 0, lent++; return S_OK; }
static HRESULT STDMETHODCALLTYPE library_attr(Kind *t, TLIBATTR **a) { (void)t; static TLIBATTR l; l = (TLIBATTR){OUR_LIBRARY, 0, SYS_WIN32, 4, 2, 0}; *a = &l, lent++; return S_OK; }
static HRESULT STDMETHODCALLTYPE library_find(Kind *t, REFGUID g, void **to) { (void)t; *to = NULL; if (!IsEqualGUID(g, &CONTROL_CLASS)) return TYPE_E_ELEMENTNOTFOUND; *to = &kinds[3], lent++; return S_OK; }
static void own_source(void) {
    static void *info_way[22], *library_way[13];
    info_way[0] = library_way[0] = kind_query, info_way[1] = library_way[1] = kind_hold, info_way[2] = library_way[2] = kind_let;
    info_way[3] = kind_attr, info_way[8] = kind_ref, info_way[9] = kind_flags, info_way[14] = kind_of, info_way[18] = kind_library, info_way[19] = kind_attr_back;
    library_way[6] = library_find, library_way[7] = library_attr, library_way[12] = kind_attr_back;
    for (int i = 0; i < 4; i++) kinds[i] = (Kind){i ? info_way : library_way, i};
    GUID g;
    IID i;
    unsigned short major = 1, minor = 1;
    type = (ITypeInfo *)&kinds[1], lent = 0;
    CHECK(AtlGetObjectSourceInterface((IUnknown *)&ole, &g, &i, &major, &minor) == S_OK && IsEqualGUID(&g, &OUR_LIBRARY) && IsEqualIID(&i, &OUR_EVENTS) && major == 4 && minor == 2);
    CHECK(!lent && !held);
    type = NULL;
}

static IStream *shared;
static HANDLE event;
static DWORD WINAPI other(void *p) {
    (void)p;
    CHECK(CoInitializeEx(NULL, COINIT_MULTITHREADED) == S_OK);
    IUnknown *u = NULL;
    for (int i = 0; i < 2; i++) { u = NULL; CHECK(AtlUnmarshalPtr(shared, &IID_IUnknown, &u) == S_OK && u); if (u) IUnknown_Release(u); }
    CoUninitialize();
    PostThreadMessageW((DWORD)(ULONG_PTR)p, WM_APP, 0, 0);
    Sleep(50);
    SetEvent(event);
    return 0;
}
static void rest(void) {
    DWORD cookie = 0;
    CHECK(AtlAdvise((IUnknown *)&ole, &ears, &OUR_EVENTS, &cookie) == S_OK && cookie == 77 && sink == &ears && ears_held == 2);
    CHECK(AtlAdvise((IUnknown *)&ole, &ears, &OUR_EVENTS, &cookie) == CONNECT_E_ADVISELIMIT && AtlUnadvise((IUnknown *)&ole, &OUR_EVENTS, 5) == CONNECT_E_NOCONNECTION);
    CHECK(AtlUnadvise((IUnknown *)&ole, &OUR_EVENTS, 77) == S_OK && !sink && ears_held == 1 && held == 0);
    CHECK(AtlAdvise(&ears, &ears, &OUR_EVENTS, &cookie) == E_NOINTERFACE && AtlAdvise(NULL, &ears, &OUR_EVENTS, &cookie) == E_INVALIDARG);

    // An interface for another thread, twice from one stream, while this one waits with its messages.
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(AtlMarshalPtrInProc(&ears, &IID_IUnknown, &shared) == S_OK && shared && ears_held > 1);
    HANDLE t = CreateThread(NULL, 0, other, (void *)(ULONG_PTR)GetCurrentThreadId(), 0, NULL);
    CHECK(AtlWaitWithMessageLoop(event) == TRUE && WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    MSG m;
    CHECK(!PeekMessageW(&m, NULL, WM_APP, WM_APP, PM_REMOVE));
    CHECK(AtlFreeMarshalStream(shared) == S_OK && ears_held == 1 && AtlFreeMarshalStream(NULL) == S_OK);
    shared = (void *)1;
    CHECK(FAILED(AtlMarshalPtrInProc(&ears, &IID_IStream, &shared)) && !shared && ears_held == 1);
    PostQuitMessage(3);
    CHECK(AtlWaitWithMessageLoop(event) == FALSE && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE) && m.message == WM_QUIT && m.wParam == 3);
    SetEvent(event);
    CHECK(AtlWaitWithMessageLoop(event) == TRUE);

    HDC screen = GetDC(NULL), dc = AtlCreateTargetDC(screen, NULL);
    int across = GetDeviceCaps(screen, LOGPIXELSX), down = GetDeviceCaps(screen, LOGPIXELSY);
    CHECK(dc == screen);
    dc = AtlCreateTargetDC(NULL, NULL);
    CHECK(dc && dc != screen && GetDeviceCaps(dc, LOGPIXELSX) == across), DeleteDC(dc);
    struct { DVTARGETDEVICE d; WCHAR more[20]; } target = {{sizeof target, 0, 0, 0, 0, {0}}, L"DISPLAY"};
    target.d.tdDriverNameOffset = (BYTE *)target.more - (BYTE *)&target;
    dc = AtlCreateTargetDC(screen, &target.d);
    CHECK(dc && dc != screen && GetDeviceCaps(dc, LOGPIXELSX) == across), DeleteDC(dc);
    ReleaseDC(NULL, screen);
    SIZEL a = {2540, 1270}, b;
    AtlHiMetricToPixel(&a, &b), CHECK(b.cx == across && b.cy == MulDiv(1270, down, 2540));
    a.cx = across, a.cy = -down, AtlPixelToHiMetric(&a, &b), CHECK(b.cx == 2540 && b.cy == -2540);
    AtlPixelToHiMetric(&a, &a), CHECK(a.cx == 2540 && a.cy == -2540);
}

int main(void) {
    HMODULE m = LoadLibraryW(L"atl.dll");
    CHECK(m != NULL);
    if (!m) return 1;
#define LOAD(n, k) CHECK((n = (n##_t)(void *)GetProcAddress(m, #n)) && (void *)n == (void *)GetProcAddress(m, MAKEINTRESOURCEA(k)))
    LOAD(AtlAdvise, 10); LOAD(AtlUnadvise, 11); LOAD(AtlFreeMarshalStream, 12); LOAD(AtlMarshalPtrInProc, 13); LOAD(AtlUnmarshalPtr, 14); LOAD(AtlWaitWithMessageLoop, 24);
    LOAD(AtlCreateTargetDC, 26); LOAD(AtlHiMetricToPixel, 27); LOAD(AtlPixelToHiMetric, 28); LOAD(AtlAxDialogBoxW, 35); LOAD(AtlAxCreateDialogW, 37); LOAD(AtlAxCreateDialogA, 38);
    LOAD(AtlAxCreateControl, 39); LOAD(AtlAxCreateControlEx, 40); LOAD(AtlAxAttachControl, 41); LOAD(AtlAxWinInit, 42); LOAD(AtlAxGetControl, 47); LOAD(AtlAxGetHost, 48);
    LOAD(AtlGetObjectSourceInterface, 54);
    if (bad) return printf("atl: %d checks, %d failed\n", checks, bad), 1;
    CHECK(OleInitialize(NULL) == S_OK);
    DWORD cookie;
    CHECK(CoRegisterClassObject(&CONTROL_CLASS, (IUnknown *)&factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &cookie) == S_OK);
    HKEY k;
    for (int i = 0; i < 2; i++) {
        CHECK(!RegCreateKeyExW(HKEY_CURRENT_USER, i ? L"Software\\Classes\\Mast.TestControl.1\\CLSID" : L"Software\\Classes\\Mast.TestControl\\CLSID", 0, NULL, 0, KEY_WRITE, NULL, &k, NULL));
        RegSetValueExW(k, NULL, 0, REG_SZ, (BYTE *)NAME, 2 * lstrlenW(NAME) + 2), RegCloseKey(k);
    }
    WNDCLASSEXW c = {.cbSize = sizeof c};
    CHECK(!GetClassInfoExW(GetModuleHandleW(NULL), L"AtlAxWin", &c));
    SetLastError(5);
    CHECK(AtlAxWinInit() && AtlAxWinInit() && GetLastError() == 5);
    CHECK(GetClassInfoExW(GetModuleHandleW(NULL), L"AtlAxWin", &c) && c.style & CS_GLOBALCLASS);
    parent = CreateWindowExW(0, L"STATIC", L"Parent", WS_POPUP, 0, 0, 500, 400, NULL, NULL, NULL, NULL);
    CHECK(parent != NULL);
    hosting();
    dialogs();
    own_source();
    if (sizeof(void *) == 8) source();
    rest();
    CHECK(CoRevokeClassObject(cookie) == S_OK);
    DestroyWindow(parent);
    OleUninitialize();
    printf("atl: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}

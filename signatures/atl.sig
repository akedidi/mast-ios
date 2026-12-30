# atl.dll: ActiveX controls in a program's windows, and some help with COM. See runtime/src/atl.rt. The ordinals are Windows', from a
# list of its DLL's exports. The names below are left out, as only ATL's headers tell what they take, and Mast has nothing from those:
# AtlModuleInit, AtlModuleTerm, AtlModuleGetClassObject, AtlModuleRegisterServer and the other AtlModule functions, AtlInternalQueryInterface,
# whose map has no page, AtlComPtrAssign, AtlComQIPtrAssign, AtlSetErrorInfo, AtlSetErrorInfo2, AtlDevModeW2A, AtlGetVersion, AtlIPersistStreamInit_
# and AtlIPersistPropertyBag_ with their endings, and AtlRegisterClassCategoriesHelper.
# Partial: a control has a window of its own; see the file for the rest.
dll atl.dll 0x197400000

module atl -
AtlAdvise i32(ptr,ptr,ptr,ptr) @10 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/connection-point-global-functions#atladvise
AtlUnadvise i32(ptr,ptr,u32) @11 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/connection-point-global-functions#atlunadvise
AtlFreeMarshalStream i32(ptr) @12 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/marshaling-global-functions#atlfreemarshalstream
AtlMarshalPtrInProc i32(ptr,ptr,ptr) @13 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/marshaling-global-functions#atlmarshalptrinproc
AtlUnmarshalPtr i32(ptr,ptr,ptr) @14 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/marshaling-global-functions#atlunmarshalptr
AtlWaitWithMessageLoop bool(handle) @24 partial https://learn.microsoft.com/en-us/cpp/atl/reference/event-handling-global-functions#atlwaitwithmessageloop
AtlCreateTargetDC handle(handle,ptr) @26 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/device-context-global-functions#atlcreatetargetdc
AtlHiMetricToPixel void(ptr,ptr) @27 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/pixel-himetric-conversion-global-functions#atlhimetrictopixel
AtlPixelToHiMetric void(ptr,ptr) @28 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/pixel-himetric-conversion-global-functions#atlpixeltohimetric
DllCanUnloadNow i32() @33 implemented https://learn.microsoft.com/en-us/windows/win32/api/combaseapi/nf-combaseapi-dllcanunloadnow
AtlAxDialogBoxW i64(handle,ptr,handle,ptr,i64) @35 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxdialogbox
AtlAxDialogBoxA i64(handle,ptr,handle,ptr,i64) @36 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxdialogbox
AtlAxCreateDialogW handle(handle,ptr,handle,ptr,i64) @37 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxcreatedialog
AtlAxCreateDialogA handle(handle,ptr,handle,ptr,i64) @38 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxcreatedialog
AtlAxCreateControl i32(ptr,handle,ptr,ptr) @39 partial https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxcreatecontrol
AtlAxCreateControlEx i32(ptr,handle,ptr,ptr,ptr,ptr,ptr) @40 partial https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxcreatecontrolex
AtlAxAttachControl i32(ptr,handle,ptr) @41 partial https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxattachcontrol
AtlAxWinInit bool() @42 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxwininit
AtlAxGetControl i32(handle,ptr) @47 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxgetcontrol
AtlAxGetHost i32(handle,ptr) @48 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlaxgethost
AtlGetObjectSourceInterface i32(ptr,ptr,ptr,ptr,ptr) @54 implemented https://learn.microsoft.com/en-us/cpp/atl/reference/composite-control-global-functions#atlgetobjectsourceinterface
DllGetClassObject i32(ptr,ptr,ptr) @61 partial https://learn.microsoft.com/en-us/windows/win32/api/combaseapi/nf-combaseapi-dllgetclassobject
DllRegisterServer i32() @62 implemented https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllregisterserver
DllUnregisterServer i32() @63 implemented https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllunregisterserver

# The methods of Mast's own objects, and the procedure of the windows.
same ole32.dll MastObject_QueryInterface MastObject_AddRef MastObject_Release
MastAx_Proc i64(handle,u32,u64,i64) implemented -
MastAx_None1 i32(ptr) implemented -
MastAx_None2 i32(ptr,ptr) implemented -
MastAx_Fine1 i32(ptr) implemented -
MastAx_Fine2 i32(ptr,ptr) implemented -
MastAx_GetMoniker i32(ptr,u32,u32,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleclientsite-getmoniker
MastAx_GetContainer i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleclientsite-getcontainer
MastAx_GetWindow i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-iolewindow-getwindow
MastAx_Activated i32(ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplacesite-oninplaceactivate
MastAx_Deactivated i32(ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplacesite-oninplacedeactivate
MastAx_GetWindowContext i32(ptr,ptr,ptr,ptr,ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplacesite-getwindowcontext
MastAx_Scroll i32(ptr,i64) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplacesite-scroll
MastAx_OnPosRectChange i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplacesite-onposrectchange
MastAx_GetExtendedControl i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/ocidl/nf-ocidl-iolecontrolsite-getextendedcontrol
MastAx_TransformCoords i32(ptr,ptr,ptr,u32) implemented https://learn.microsoft.com/en-us/windows/win32/api/ocidl/nf-ocidl-iolecontrolsite-transformcoords
MastAx_ControlKey i32(ptr,ptr,u32) implemented https://learn.microsoft.com/en-us/windows/win32/api/ocidl/nf-ocidl-iolecontrolsite-translateaccelerator
MastAx_GetBorder i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceuiwindow-getborder
MastAx_RequestBorderSpace i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceuiwindow-requestborderspace
MastAx_SetBorderSpace i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceuiwindow-setborderspace
MastAx_SetActiveObject i32(ptr,ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceuiwindow-setactiveobject
MastAx_InsertMenus i32(ptr,handle,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceframe-insertmenus
MastAx_SetMenu i32(ptr,handle,handle,handle) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceframe-setmenu
MastAx_FrameKey i32(ptr,ptr,u16) implemented https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nf-oleidl-ioleinplaceframe-translateaccelerator
MastAx_GetTypeInfoCount i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oaidl/nf-oaidl-idispatch-gettypeinfocount
MastAx_GetTypeInfo i32(ptr,u32,u32,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oaidl/nf-oaidl-idispatch-gettypeinfo
MastAx_GetIDsOfNames i32(ptr,ptr,ptr,u32,u32,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/oaidl/nf-oaidl-idispatch-getidsofnames
MastAx_Invoke i32(ptr,i32,ptr,u32,u16,ptr,ptr,ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/com/ambient-properties
data MastAtlTables 2560

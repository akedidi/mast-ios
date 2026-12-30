# mlang.dll: Internet Explorer's help with code pages, languages and fonts. See runtime/src/mlang.rt. GetGlobalFontLinkObject is left out:
# no page tells its arguments.
dll mlang.dll 0x197200000

module mlang -
DllGetClassObject i32(ptr,ptr,ptr) implemented https://learn.microsoft.com/en-us/windows/win32/api/combaseapi/nf-combaseapi-dllgetclassobject
DllCanUnloadNow i32() implemented https://learn.microsoft.com/en-us/windows/win32/api/combaseapi/nf-combaseapi-dllcanunloadnow
DllRegisterServer i32() implemented https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllregisterserver
DllUnregisterServer i32() implemented https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllunregisterserver
ConvertINetString i32(ptr,u32,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741106(v=vs.85)
ConvertINetMultiByteToUnicode i32(ptr,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741105(v=vs.85)
ConvertINetUnicodeToMultiByte i32(ptr,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741107(v=vs.85)
IsConvertINetStringAvailable i32(u32,u32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741202(v=vs.85)
LcidToRfc1766A i32(u32,ptr,i32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741205(v=vs.85)
LcidToRfc1766W i32(u32,ptr,i32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741205(v=vs.85)
Rfc1766ToLcidA i32(ptr,str) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741208(v=vs.85)
Rfc1766ToLcidW i32(ptr,wstr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741208(v=vs.85)

# The methods of Mast's own objects.
same ole32.dll MastObject_QueryInterface MastObject_AddRef MastObject_Release
MastLangFactory_CreateInstance i32(ptr,ptr,ptr,ptr) implemented -
MastLangFactory_LockServer i32(ptr,bool) implemented -
MastLang_GetNumberOfCodePageInfo i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740995(v=vs.85)
MastLang_GetCodePageInfo i32(ptr,u32,u16,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740992(v=vs.85)
MastLang_GetCodePageInfoOld i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741016(v=vs.85)
MastLang_GetFamilyCodePage i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740993(v=vs.85)
MastLang_EnumCodePages i32(ptr,u32,u16,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740987(v=vs.85)
MastLang_EnumCodePagesOld i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741013(v=vs.85)
MastLang_GetCharsetInfo i32(ptr,wstr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740990(v=vs.85)
MastLang_IsConvertible i32(ptr,u32,u32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741003(v=vs.85)
MastLang_ConvertString i32(ptr,ptr,u32,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740779(v=vs.85)
MastLang_ConvertStringToUnicode i32(ptr,ptr,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740981(v=vs.85)
MastLang_ConvertStringFromUnicode i32(ptr,ptr,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740781(v=vs.85)
MastLang_ConvertStringReset i32(ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740979(v=vs.85)
MastLang_GetRfc1766FromLcid i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740997(v=vs.85)
MastLang_GetLcidFromRfc1766 i32(ptr,ptr,wstr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740994(v=vs.85)
MastLang_EnumRfc1766 i32(ptr,u16,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740988(v=vs.85)
MastLang_EnumRfc1766Old i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741014(v=vs.85)
MastLang_GetRfc1766Info i32(ptr,u32,u16,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740998(v=vs.85)
MastLang_GetRfc1766InfoOld i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741021(v=vs.85)
MastLang_CreateConvertCharset i32(ptr,u32,u32,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740984(v=vs.85)
MastLang_ConvertStringInIStream i32(ptr,ptr,u32,wstr,u32,u32,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740783(v=vs.85)
MastLang_ConvertStringToUnicodeEx i32(ptr,ptr,u32,ptr,ptr,ptr,ptr,u32,wstr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740982(v=vs.85)
MastLang_ConvertStringFromUnicodeEx i32(ptr,ptr,u32,ptr,ptr,ptr,ptr,u32,wstr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740782(v=vs.85)
MastLang_DetectCodepageInIStream i32(ptr,u32,u32,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740985(v=vs.85)
MastLang_DetectInputCodepage i32(ptr,u32,u32,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740986(v=vs.85)
MastLang_ValidateCodePage i32(ptr,u32,handle) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741005(v=vs.85)
MastLang_GetCodePageDescription i32(ptr,u32,u32,ptr,i32) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740991(v=vs.85)
MastLang_IsCodePageInstallable i32(ptr,u32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741002(v=vs.85)
MastLang_SetMimeDBSource i32(ptr,u32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741004(v=vs.85)
MastLang_GetNumberOfScripts i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740996(v=vs.85)
MastLang_EnumScripts i32(ptr,u32,u16,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740989(v=vs.85)
MastLang_ValidateCodePageEx i32(ptr,u32,handle,u32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741007(v=vs.85)
MastLang_DetectOutboundCodePage i32(ptr,u32,ptr,u32,ptr,u32,ptr,ptr,wstr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740773(v=vs.85)
MastLang_DetectOutboundCodePageInIStream i32(ptr,u32,ptr,ptr,u32,ptr,ptr,wstr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740774(v=vs.85)
MastLang_GetCharCodePages i32(ptr,u16,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741065(v=vs.85)
MastLang_GetStrCodePages i32(ptr,ptr,i32,u32,ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741071(v=vs.85)
MastLang_CodePageToCodePages i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741061(v=vs.85)
MastLang_CodePagesToCodePage i32(ptr,u32,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741060(v=vs.85)
MastLang_GetFontCodePages i32(ptr,handle,handle,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741040(v=vs.85)
MastLang_MapFontOld i32(ptr,handle,u32,handle,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741049(v=vs.85)
MastLang_MapFont i32(ptr,handle,u32,u16,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741044(v=vs.85)
MastLang_ReleaseFont i32(ptr,handle) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741045(v=vs.85)
MastLang_ResetFontMapping i32(ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741046(v=vs.85)
MastLang_GetFontUnicodeRanges i32(ptr,handle,ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741041(v=vs.85)
MastLang_GetScriptFontInfo i32(ptr,u8,u32,ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741042(v=vs.85)
MastLang_CodePageToScriptID i32(ptr,u32,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741039(v=vs.85)
MastLang_BreakLineML i32(ptr,ptr,i32,i32,i32,ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741036(v=vs.85)
MastLang_BreakLineW i32(ptr,u32,ptr,i32,i32,ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741037(v=vs.85)
MastLang_BreakLineA i32(ptr,u32,u32,ptr,i32,i32,ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741035(v=vs.85)
MastLangConvert_Initialize i32(ptr,u32,u32,u32) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741059(v=vs.85)
MastLangConvert_GetSourceCodePage i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741057(v=vs.85)
MastLangConvert_GetDestinationCodePage i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741055(v=vs.85)
MastLangConvert_GetProperty i32(ptr,ptr) implemented https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741056(v=vs.85)
MastLangConvert_DoConversion i32(ptr,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741052(v=vs.85)
MastLangConvert_DoConversionToUnicode i32(ptr,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741054(v=vs.85)
MastLangConvert_DoConversionFromUnicode i32(ptr,ptr,ptr,ptr,ptr) partial https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741053(v=vs.85)
data MastLangTables 3584

<sub>[Mast](../../README.md) / [Docs](../../README.md#docs) / [Provenance](../../PROVENANCE.md) / H</sub>

# Provenance: H

[A](a.md) · [B](b.md) · [C](c.md) · [D](d.md) · [E](e.md) · [F](f.md) · [G](g.md) · [H](h.md) · [I](i.md) · [J](j.md) · [K](k.md) · [L](l.md) · [M](m.md) · [N](n.md) · [O](o.md) · [P](p.md) · [Q](q.md) · [R](r.md) · [S](s.md) · [T](t.md) · [U](u.md) · [V](v.md) · [W](w.md) · [X](x.md) · [Y](y.md) · [Z](z.md) · [Other](other.md)

Made by `tools/signatures.py provenance`. [PROVENANCE.md](../../PROVENANCE.md) says what the columns mean.

| Function | DLLs | Status | Code | Written from | Conformance tests | Review | Scan |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `HashData` | shlwapi.dll | partial | `runtime/src/shl_urls.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/shlwapi/nf-shlwapi-hashdata) | – | Waits | Waits |
| `Heap32First` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_spaces.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/tlhelp32/nf-tlhelp32-heap32first) | – | Waits | Waits |
| `Heap32ListFirst` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_spaces.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/tlhelp32/nf-tlhelp32-heap32listfirst) | – | Waits | Waits |
| `Heap32ListNext` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_spaces.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/tlhelp32/nf-tlhelp32-heap32listnext) | – | Waits | Waits |
| `Heap32Next` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_spaces.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/tlhelp32/nf-tlhelp32-heap32next) | – | Waits | Waits |
| `HeapCompact` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapcompact) | – | Waits | Waits |
| `HeapCreate` | kernelbase.dll, kernel32.dll | implemented | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapcreate) | 4 fields | Waits | Waits |
| `HeapDestroy` | kernelbase.dll, kernel32.dll | implemented | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapdestroy) | 1 fields | Waits | Waits |
| `HeapLock` | kernelbase.dll, kernel32.dll | implemented | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heaplock) | – | Waits | Waits |
| `HeapQueryInformation` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapqueryinformation) | – | Waits | Waits |
| `HeapSetInformation` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapsetinformation) | – | Waits | Waits |
| `HeapSummary` | kernelbase.dll, kernel32.dll | implemented | `runtime/src/k_spaces.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapsummary) | – | Waits | Waits |
| `HeapUnlock` | kernelbase.dll, kernel32.dll | implemented | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapunlock) | – | Waits | Waits |
| `HeapValidate` | kernelbase.dll, kernel32.dll | implemented | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapvalidate) | 2 fields | Waits | Waits |
| `HeapWalk` | kernelbase.dll, kernel32.dll | partial | `runtime/src/k_base.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapwalk) | 5 fields | Waits | Waits |
| `HideCaret` | user32.dll | implemented | `runtime/src/caret.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-hidecaret) | – | Waits | Waits |
| `HiliteMenuItem` | user32.dll | implemented | `runtime/src/menu.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-hilitemenuitem) | – | Waits | Waits |
| `HIMAGELIST_QueryInterface` | comctl32.dll | partial | `runtime/src/imagelist.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/commctrl/nf-commctrl-himagelist_queryinterface) | – | Waits | Waits |
| `HitTestThemeBackground` | uxtheme.dll | implemented | `runtime/src/theme.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/uxtheme/nf-uxtheme-hittestthemebackground) | – | Waits | Waits |
| `HlinkNavigateString` | urlmon.dll | implemented | `runtime/src/urls.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/ms775123(v=vs.85)) | – | Waits | Waits |
| `HlinkSimpleNavigateToString` | urlmon.dll | implemented | `runtime/src/urls.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/ms775123(v=vs.85)) | – | Waits | Waits |
| `HostnameStart` | hostname.exe | implemented | `runtime/src/tools.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/hostname) | – | Waits | Waits |
| `HtmlHelpA` | hhctrl.ocx | stub | `runtime/src/small.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/htmlhelp/nf-htmlhelp-htmlhelpa) | – | Waits | Waits |
| `HtmlHelpW` | hhctrl.ocx | stub | `runtime/src/small.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/htmlhelp/nf-htmlhelp-htmlhelpw) | – | Waits | Waits |
| `htonl` | ws2_32.dll | conformant | `runtime/src/winsock.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-htonl) | 1 fields | Waits | Waits |
| `htons` | ws2_32.dll | conformant | `runtime/src/winsock.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-htons) | 1 fields | Waits | Waits |
| `HttpAddFragmentToCache` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpaddfragmenttocache) | – | Waits | Waits |
| `HttpAddUrl` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpaddurl) | – | Waits | Waits |
| `HttpAddUrlToUrlGroup` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpaddurltourlgroup) | – | Waits | Waits |
| `HttpCancelHttpRequest` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcancelhttprequest) | – | Waits | Waits |
| `HttpCloseRequestQueue` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcloserequestqueue) | – | Waits | Waits |
| `HttpCloseServerSession` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcloseserversession) | – | Waits | Waits |
| `HttpCloseUrlGroup` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcloseurlgroup) | – | Waits | Waits |
| `HttpCreateHttpHandle` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcreatehttphandle) | – | Waits | Waits |
| `HttpCreateRequestQueue` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcreaterequestqueue) | – | Waits | Waits |
| `HttpCreateServerSession` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcreateserversession) | – | Waits | Waits |
| `HttpCreateUrlGroup` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpcreateurlgroup) | – | Waits | Waits |
| `HttpDeclarePush` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpdeclarepush) | – | Waits | Waits |
| `HttpDeleteServiceConfiguration` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpdeleteserviceconfiguration) | – | Waits | Waits |
| `HttpFindUrlGroupId` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpfindurlgroupid) | – | Waits | Waits |
| `HttpFlushResponseCache` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpflushresponsecache) | – | Waits | Waits |
| `HttpInitialize` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpinitialize) | – | Waits | Waits |
| `HttpIsFeatureSupported` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpisfeaturesupported) | – | Waits | Waits |
| `HttpIsHostHstsEnabled` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpishosthstsenabled) | – | Waits | Waits |
| `HttpPrepareUrl` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpprepareurl) | – | Waits | Waits |
| `HttpQueryRequestQueueProperty` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpqueryrequestqueueproperty) | – | Waits | Waits |
| `HttpQueryServerSessionProperty` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpqueryserversessionproperty) | – | Waits | Waits |
| `HttpQueryServiceConfiguration` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpqueryserviceconfiguration) | – | Waits | Waits |
| `HttpQueryUrlGroupProperty` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpqueryurlgroupproperty) | – | Waits | Waits |
| `HttpReadFragmentFromCache` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpreadfragmentfromcache) | – | Waits | Waits |
| `HttpReceiveClientCertificate` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpreceiveclientcertificate) | – | Waits | Waits |
| `HttpReceiveHttpRequest` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpreceivehttprequest) | – | Waits | Waits |
| `HttpReceiveRequestEntityBody` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpreceiverequestentitybody) | – | Waits | Waits |
| `HttpRemoveUrl` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpremoveurl) | – | Waits | Waits |
| `HttpRemoveUrlFromUrlGroup` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpremoveurlfromurlgroup) | – | Waits | Waits |
| `HTTPSCertificateTrust` | softpub.dll | stub | `runtime/src/small.rt` | no page of its own | – | Waits | Waits |
| `HttpSendHttpResponse` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpsendhttpresponse) | – | Waits | Waits |
| `HttpSendResponseEntityBody` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpsendresponseentitybody) | – | Waits | Waits |
| `HttpSetRequestProperty` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpsetrequestproperty) | – | Waits | Waits |
| `HttpSetRequestQueueProperty` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpsetrequestqueueproperty) | – | Waits | Waits |
| `HttpSetServerSessionProperty` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpsetserversessionproperty) | – | Waits | Waits |
| `HttpSetServiceConfiguration` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpsetserviceconfiguration) | – | Waits | Waits |
| `HttpSetUrlGroupProperty` | httpapi.dll | partial | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpseturlgroupproperty) | – | Waits | Waits |
| `HTTPSFinalProv` | softpub.dll | stub | `runtime/src/small.rt` | no page of its own | – | Waits | Waits |
| `HttpShutdownRequestQueue` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpshutdownrequestqueue) | – | Waits | Waits |
| `HttpTerminate` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpterminate) | – | Waits | Waits |
| `HttpUpdateServiceConfiguration` | httpapi.dll | stub | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpupdateserviceconfiguration) | – | Waits | Waits |
| `HttpWaitForDemandStart` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpwaitfordemandstart) | – | Waits | Waits |
| `HttpWaitForDisconnect` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpwaitfordisconnect) | – | Waits | Waits |
| `HttpWaitForDisconnectEx` | httpapi.dll | implemented | `runtime/src/httpapi.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/http/nf-http-httpwaitfordisconnectex) | – | Waits | Waits |
| `HttpWebSocketClose` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpwebsocketclose) | – | Waits | Waits |
| `HttpWebSocketCompleteUpgrade` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpwebsocketcompleteupgrade) | – | Waits | Waits |
| `HttpWebSocketQueryCloseStatus` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpwebsocketqueryclosestatus) | – | Waits | Waits |
| `HttpWebSocketReceive` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpwebsocketreceive) | – | Waits | Waits |
| `HttpWebSocketSend` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpwebsocketsend) | – | Waits | Waits |
| `HttpWebSocketShutdown` | wininet.dll | stub | `runtime/src/inet.rt` | [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/wininet/nf-wininet-httpwebsocketshutdown) | – | Waits | Waits |
| `hypot` | ucrtbase.dll, msvcrt.dll, msvcr100.dll, msvcr110.dll, msvcr120.dll, msvcr80.dll, msvcr90.dll | partial | the Mac's C library | [Microsoft Learn](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/hypot-hypotf-hypotl-hypot-hypotf-hypotl) | 2 fields | Waits | Waits |
| `hypotf` | ucrtbase.dll, msvcrt.dll, msvcr100.dll, msvcr110.dll, msvcr120.dll, msvcr80.dll, msvcr90.dll | partial | the Mac's C library | [Microsoft Learn](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/hypot-hypotf-hypotl-hypot-hypotf-hypotl) | – | Waits | Waits |

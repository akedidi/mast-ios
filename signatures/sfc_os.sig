# sfc_os.dll: where Windows has the functions of sfc.dll, and two that only its logon calls, which has nothing to do here.
dll sfc_os.dll 0x196A00000

SfcIsFileProtected = sfc.SfcIsFileProtected
SfcGetNextProtectedFile = sfc.SfcGetNextProtectedFile

module small -
SfcWLEventLogon u32(ptr) stub 0 -
SfcWLEventLogoff u32(ptr) stub 0 -

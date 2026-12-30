# softpub.dll: Windows' own steps of WinVerifyTrust, which it finds by their names in the registry and calls with its
# CRYPT_PROVIDER_DATA. Mast's WinVerifyTrust has no such steps, see runtime/src/trust.rt, so none has anything to work on:
# TRUST_E_PROVIDER_UNKNOWN. Left out are AddPersonalTrustDBPages and FindCertsByIssuer, whose arguments no page tells.
dll softpub.dll 0x196C00000

OpenPersonalTrustDBDialog = wintrust.OpenPersonalTrustDBDialog

module small -
SoftpubInitialize i32(ptr) stub 0x800B0001 -
SoftpubLoadMessage i32(ptr) stub 0x800B0001 -
SoftpubLoadSignature i32(ptr) stub 0x800B0001 -
SoftpubCheckCert i32(ptr) stub 0x800B0001 -
SoftpubAuthenticode i32(ptr) stub 0x800B0001 -
SoftpubCleanup i32(ptr) stub 0x800B0001 -
SoftpubDefCertInit i32(ptr) stub 0x800B0001 -
SoftpubDumpStructure i32(ptr) stub 0x800B0001 -
GenericChainCertificateTrust i32(ptr) stub 0x800B0001 -
GenericChainFinalProv i32(ptr) stub 0x800B0001 -
HTTPSCertificateTrust i32(ptr) stub 0x800B0001 -
HTTPSFinalProv i32(ptr) stub 0x800B0001 -
DriverInitializePolicy i32(ptr) stub 0x800B0001 -
DriverFinalPolicy i32(ptr) stub 0x800B0001 -
DriverCleanupPolicy i32(ptr) stub 0x800B0001 -
OfficeInitializePolicy i32(ptr) stub 0x800B0001 -
OfficeCleanupPolicy i32(ptr) stub 0x800B0001 -
SoftpubLoadDefUsageCallData bool(str,ptr) stub 0 50
SoftpubFreeDefUsageCallData bool(str,ptr) stub 0 50
DllRegisterServer i32() stub 0 - https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllregisterserver
DllUnregisterServer i32() stub 0 - https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllunregisterserver

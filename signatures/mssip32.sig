# mssip32.dll: what reads and writes signatures in files, which wintrust.dll has here too.
dll mssip32.dll 0x196E00000

CryptSIPCreateIndirectData = wintrust.CryptSIPCreateIndirectData
CryptSIPGetSignedDataMsg = wintrust.CryptSIPGetSignedDataMsg
CryptSIPPutSignedDataMsg = wintrust.CryptSIPPutSignedDataMsg
CryptSIPRemoveSignedDataMsg = wintrust.CryptSIPRemoveSignedDataMsg
CryptSIPVerifyIndirectData = wintrust.CryptSIPVerifyIndirectData

module small -
# Older than any page of Microsoft's.
CryptSIPGetInfo bool(ptr) stub 0 50
CryptSIPGetRegWorkingFlags bool(ptr) stub 0 50
DllRegisterServer i32() stub 0 - https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllregisterserver
DllUnregisterServer i32() stub 0 - https://learn.microsoft.com/en-us/windows/win32/api/olectl/nf-olectl-dllunregisterserver

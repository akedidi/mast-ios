// SPDX-License-Identifier: AGPL-3.0-only
// Windows-side acceptance probe. No service host ABI calls here.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
static int failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s error=%lu\n",__LINE__,#x,GetLastError()); failures++; } } while (0)
static DWORD WINAPI writer(void *unused) {
    (void)unused; Sleep(600);
    HANDLE file=CreateFileW(L"watch\\created.txt",GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_ALWAYS,0,NULL);
    DWORD n; if(file!=INVALID_HANDLE_VALUE) { WriteFile(file,"data",4,&n,NULL);CloseHandle(file); }
    return 0;
}
static void changes(void) {
    CreateDirectoryW(L"watch",NULL);DeleteFileW(L"watch\\created.txt");
    HANDLE directory=CreateFileW(L"watch",FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,NULL);
    CHECK(directory!=INVALID_HANDLE_VALUE);
    OVERLAPPED ask={0};ask.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    DWORD bytes=0;DWORD buffer[1024];
    CHECK(ReadDirectoryChangesW(directory,buffer,sizeof buffer,FALSE,FILE_NOTIFY_CHANGE_FILE_NAME,&bytes,&ask,NULL));
    HANDLE thread=CreateThread(NULL,0,writer,NULL,0,NULL);
    CHECK(WaitForSingleObject(ask.hEvent,5000)==WAIT_OBJECT_0);
    CHECK(GetOverlappedResult(directory,&ask,&bytes,FALSE));
    int added=0;DWORD offset=0;
    while(bytes && offset+12<=bytes) {
        FILE_NOTIFY_INFORMATION *note=(void *)((char *)buffer+offset);
        if(note->Action==FILE_ACTION_ADDED && note->FileNameLength==22 && !memcmp(note->FileName,L"created.txt",22)) added=1;
        if(!note->NextEntryOffset)break;offset+=note->NextEntryOffset;
    }
    CHECK(added);
    CloseHandle(ask.hEvent); ZeroMemory(&ask,sizeof ask);ask.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(ReadDirectoryChangesW(directory,buffer,sizeof buffer,FALSE,FILE_NOTIFY_CHANGE_FILE_NAME,&bytes,&ask,NULL));
    CHECK(CancelIoEx(directory,&ask));
    CHECK(WaitForSingleObject(ask.hEvent,5000)==WAIT_OBJECT_0);
    CHECK(!GetOverlappedResult(directory,&ask,&bytes,FALSE) && GetLastError()==ERROR_OPERATION_ABORTED);
    WaitForSingleObject(thread,5000);CloseHandle(thread);CloseHandle(ask.hEvent);CloseHandle(directory);
    DeleteFileW(L"watch\\created.txt");RemoveDirectoryW(L"watch");
    printf("CHANGES done\n");fflush(stdout);
}
static void printing(void) {
    HDC dc=CreateDCW(L"WINSPOOL",L"Microsoft Print to PDF",NULL,NULL);CHECK(dc!=NULL);
    if(!dc)return;
    DOCINFOW doc={sizeof doc,L"Windows iOS service probe",L"C:\\service-probe.pdf",NULL,0};
    CHECK(StartDocW(dc,&doc)>0);CHECK(StartPage(dc)>0);
    RECT box={0,0,300,300};HBRUSH brush=CreateSolidBrush(RGB(0,255,0));
    CHECK(FillRect(dc,&box,brush));DeleteObject(brush);
    CHECK(EndPage(dc)>0);CHECK(EndDoc(dc)>0);DeleteDC(dc);
    DWORD size=0;HANDLE pdf=CreateFileW(L"C:\\service-probe.pdf",GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    CHECK(pdf!=INVALID_HANDLE_VALUE);
    if(pdf!=INVALID_HANDLE_VALUE){char head[5]={0};DWORD n;CHECK(ReadFile(pdf,head,5,&n,NULL) && n==5 && !memcmp(head,"%PDF-",5));size=GetFileSize(pdf,NULL);CloseHandle(pdf);CHECK(size>100);}
    printf("PRINT done bytes=%lu\n",size);fflush(stdout);
}
static LRESULT CALLBACK window_proc(HWND hwnd,UINT message,WPARAM a,LPARAM b) {
    if(message==WM_COMMAND && LOWORD(a)==100){FILE *f=fopen("voice-pressed.txt","w");if(f){fputs("pressed",f);fclose(f);}DestroyWindow(hwnd);return 0;}
    if(message==WM_DESTROY){PostQuitMessage(0);return 0;}return DefWindowProcW(hwnd,message,a,b);
}
static void accessibility(void) {
    WNDCLASSW type={0};type.lpfnWndProc=window_proc;type.lpszClassName=L"IOSServicesProbe";type.hInstance=GetModuleHandleW(NULL);RegisterClassW(&type);
    HWND window=CreateWindowW(type.lpszClassName,L"Services acceptance",WS_OVERLAPPEDWINDOW,30,30,400,240,NULL,NULL,type.hInstance,NULL);
    CHECK(window!=NULL);
    CreateWindowW(L"BUTTON",L"Native accessibility action",WS_CHILD|WS_VISIBLE|WS_TABSTOP,10,20,250,45,window,(HMENU)100,type.hInstance,NULL);
    ShowWindow(window,SW_SHOW);SetTimer(window,1,15000,NULL);
    MSG msg;while(GetMessageW(&msg,NULL,0,0)>0){if(msg.message==WM_TIMER){DestroyWindow(window);break;}TranslateMessage(&msg);DispatchMessageW(&msg);}
    CHECK(GetFileAttributesW(L"voice-pressed.txt")!=INVALID_FILE_ATTRIBUTES);
    printf("VOICE done\n");fflush(stdout);
}
static void selector(void) {
    WCHAR file[MAX_PATH]=L"";OPENFILENAMEW ofn={0};ofn.lStructSize=sizeof ofn;ofn.lpstrFile=file;ofn.nMaxFile=MAX_PATH;ofn.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    CHECK(!GetOpenFileNameW(&ofn));CHECK(CommDlgExtendedError()==0);
    puts("PICKER cancellation done");fflush(stdout);
}
int main(int argc,char **argv) {
    if(argc>1 && !strcmp(argv[1],"voice"))accessibility();
    else if(argc>1 && !strcmp(argv[1],"picker"))selector();
    else {changes();printing();}
    printf("RESULT failures=%d\n",failures);fflush(stdout);return failures;
}

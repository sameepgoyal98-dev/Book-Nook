#pragma once
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
typedef wchar_t W;
typedef void *H;
typedef intptr_t I;
typedef uintptr_t U;
typedef unsigned int D;
typedef int32_t HR;
typedef uint8_t B;
typedef struct {int l,t,r,b;} Rect;
typedef struct {int x,y;} Point;
typedef struct { D d; unsigned short a,b; B tail[8]; } Guid;
typedef I (*WndProc)(H,D,U,I);
typedef struct {D size,style; WndProc proc; int classExtra,windowExtra; H inst,icon,cursor,bg; const W *menu,*name; H smallIcon;} WClass;
typedef struct {H hwnd; D msg; U w; I l; D time; Point point; D privateValue;} Msg;
typedef struct {H dc; int erase; Rect rc; int restore,incUpdate; B reserved[32];} Paint;
typedef struct {D size; H owner,instance; const W *filter; W *custom; D customMax,index; W *file; D max; W *fileTitle; D titleMax; const W *initial,*title; D flags; unsigned short offset,extension; const W *defaultExt; I customData; H hook; const W *template; H reserved; D reserved2,flagsEx;} OpenFile;
typedef struct {D size; int width,height; unsigned short planes,bits; D compression,bytes; int xpm,ypm;D used,important;} DibHead;
typedef struct {D size,mask; int min,max; D page; int pos,track;} ScrollInfo;
typedef struct {int w,h;} Size;
typedef struct {D ctlType,ctlId,itemId,action,state;H hwnd,dc;Rect rc;U data;} DrawItem;
typedef struct {Point reserved,maxSize,maxPos,minTrack,maxTrack;} MinMax;
typedef struct {D low, high;} FileTime;
typedef struct {D attrs; FileTime created,accessed,written; D high,low;} FileInfo;
typedef struct {D size;Rect bounds,work;D flags;} MonitorInfo;
#define countof(a) ((int)(sizeof(a)/sizeof((a)[0])))
#define RID(n) ((const W *)(U)(n))
#define rgb(r,g,b) ((D)((r)|((g)<<8)|((b)<<16)))
#define LOW(x) ((unsigned short)(x))
#define HIGH(x) ((unsigned short)(((U)(x)>>16)&65535))
#define PACK(x,y) ((U)(unsigned short)(x)|((U)(unsigned short)(y)<<16))
#define WM_APP 0x8000
#define STATIC_ASSERT(s) _Static_assert((s),#s)
STATIC_ASSERT(sizeof(W)==2);
STATIC_ASSERT(sizeof(OpenFile)==152);
STATIC_ASSERT(sizeof(Msg)==48);
STATIC_ASSERT(sizeof(WClass)==80);
STATIC_ASSERT(sizeof(Paint)==72);
STATIC_ASSERT(sizeof(DibHead)==40);
void *malloc(size_t);void *calloc(size_t,size_t);void *realloc(void*,size_t);void free(void*);
void *memcpy(void*,const void*,size_t);void *memmove(void*,const void*,size_t);void *memset(void*,int,size_t);int memcmp(const void*,const void*,size_t);
size_t strlen(const char*);int strcmp(const char*,const char*);int _stricmp(const char*,const char*);
size_t wcslen(const W*);int _wcsicmp(const W*,const W*);int wcsncmp(const W*,const W*,size_t);W *wcsrchr(const W*,W);int _snwprintf(W*,size_t,const W*,...);
H GetModuleHandleW(const W*);void ExitProcess(D);D GetLastError(void);H GetProcessHeap(void);
H CreateFileW(const W*,D,D,H,D,D,H);int ReadFile(H,void*,D,D*,H);int GetFileSizeEx(H,int64_t*);
int CloseHandle(H);int CreateDirectoryW(const W*,H);D GetFileAttributesW(const W*);int SetFileAttributesW(const W*,D);int GetFileAttributesExW(const W*,int,FileInfo*);
int CopyFileW(const W*,const W*,int);int MoveFileExW(const W*,const W*,D);int DeleteFileW(const W*);D GetCurrentProcessId(void);
int MultiByteToWideChar(D,D,const char*,int,W*,int);int WideCharToMultiByte(D,D,const W*,int,char*,int,const char*,int*);
D GetFullPathNameW(const W*,D,W*,W**);W *GetCommandLineW(void);H LocalFree(H);H GlobalAlloc(D,size_t);H GlobalLock(H);int GlobalUnlock(H);H GlobalFree(H);
H CreateEventW(H,int,int,const W*);int SetEvent(H);D WaitForSingleObject(H,D);void Sleep(D);uint64_t GetTickCount64(void);
H CreateThread(H,size_t,D(*)(H),H,D,D*);H InterlockedExchangePointer(H volatile*,H);H CreateMutexW(H,int,const W*);
unsigned short RegisterClassExW(const WClass*);H CreateWindowExW(D,const W*,const W*,D,int,int,int,int,H,H,H,H);I DefWindowProcW(H,D,U,I);
I GetMessageExtraInfo(void);int GetPointerType(D,D*);int GetMessageW(Msg*,H,D,D);int TranslateMessage(const Msg*);I DispatchMessageW(const Msg*);void PostQuitMessage(int);I SendMessageW(H,D,U,I);int PostMessageW(H,D,U,I);
int ShowWindow(H,int);int UpdateWindow(H);int MoveWindow(H,int,int,int,int,int);int GetClientRect(H,Rect*);int GetWindowRect(H,Rect*);int SetWindowPos(H,H,int,int,int,int,D);int InvalidateRect(H,const Rect*,int);
int SetWindowTextW(H,const W*);int GetWindowTextW(H,W*,int);int GetWindowTextLengthW(H);int EnableWindow(H,int);H GetFocus(void);H SetFocus(H);short GetKeyState(int);int IsChild(H,H);
H LoadCursorW(H,const W*);H LoadIconW(H,const W*);H BeginPaint(H,Paint*);int EndPaint(H,const Paint*);int FillRect(H,const Rect*,H);int DrawTextW(H,const W*,int,Rect*,D);
int DrawFocusRect(H,const Rect*);H GetDC(H);int ReleaseDC(H,H);int DestroyWindow(H);int MessageBoxW(H,const W*,const W*,D);int SetForegroundWindow(H);int IsDialogMessageW(H,Msg*);
H CreatePopupMenu(void);int AppendMenuW(H,D,U,const W*);int TrackPopupMenu(H,D,int,int,int,H,const Rect*);int DestroyMenu(H);int GetCursorPos(Point*);int ClientToScreen(H,Point*);
int OpenClipboard(H);int EmptyClipboard(void);H SetClipboardData(D,H);int CloseClipboard(void);H SetCapture(H);int ReleaseCapture(void);
I SetWindowLongPtrW(H,int,I);I CallWindowProcW(WndProc,H,D,U,I);int AdjustWindowRectEx(Rect*,D,int,D);int SystemParametersInfoW(D,D,void*,D);
U SetTimer(H,U,D,H);int KillTimer(H,U);H MonitorFromWindow(H,D);H MonitorFromPoint(Point,D);int GetMonitorInfoW(H,MonitorInfo*);D GetDpiForWindow(H);
H CreateSolidBrush(D);int DeleteObject(H);H SelectObject(H,H);int SetBkMode(H,int);D SetBkColor(H,D);D SetTextColor(H,D);
H CreateFontW(int,int,int,int,int,D,D,D,D,D,D,D,D,const W*);int RoundRect(H,int,int,int,int,int,int);H CreatePen(int,int,D);H GetStockObject(int);int SetStretchBltMode(H,int);int SetBrushOrgEx(H,int,int,Point*);
int StretchDIBits(H,int,int,int,int,int,int,int,int,const void*,const void*,D,D);int GetDeviceCaps(H,int);int SetScrollInfo(H,int,const ScrollInfo*,int);int GetScrollInfo(H,int,ScrollInfo*);int ShowScrollBar(H,int,int);
int GetOpenFileNameW(OpenFile*);W **CommandLineToArgvW(const W*,int*);HR SHGetFolderPathW(H,int,H,D,W*);void DragAcceptFiles(H,int);D DragQueryFileW(H,D,W*,D);void DragFinish(H);
H SHCreateMemStream(const B*,D);HR RoInitialize(int);void RoUninitialize(void);HR WindowsCreateString(const W*,D,H*);HR WindowsDeleteString(H);
HR RoGetActivationFactory(H,const Guid*,H*);HR RoActivateInstance(H,H*);HR CreateRandomAccessStreamOnFile(const W*,D,const Guid*,H*);
HR CreateStreamOverRandomAccessStream(H,const Guid*,H*);
HR CreateRandomAccessStreamOverStream(H,int,const Guid*,H*);HR CreateStreamOnHGlobal(H,int,H*);HR CoInitializeEx(H,D);void CoUninitialize(void);
typedef struct {D version; H callback; int suppressThread,suppressCodecs;} GdiInput;
typedef struct {D w,h;int stride,format;H scan;U reserved;} LockedBitmap;
int GdiplusStartup(U*,const GdiInput*,H);void GdiplusShutdown(U);int GdipCreateBitmapFromStream(H,H*);int GdipGetImageWidth(H,D*);int GdipGetImageHeight(H,D*);int GdipDisposeImage(H);int GdipBitmapLockBits(H,const void*,D,int,LockedBitmap*);int GdipBitmapUnlockBits(H,LockedBitmap*);
typedef struct sqlite3 db_t;
typedef struct sqlite3_stmt stmt_t;
int sqlite3_open16(const void*,db_t**);int sqlite3_close(db_t*);int sqlite3_busy_timeout(db_t*,int);int sqlite3_exec(db_t*,const char*,H,H,char**);
int sqlite3_prepare_v2(db_t*,const char*,int,stmt_t**,const char**);int sqlite3_step(stmt_t*);int sqlite3_finalize(stmt_t*);int sqlite3_bind_int(stmt_t*,int,int);
int sqlite3_bind_text16(stmt_t*,int,const void*,int,H);int sqlite3_column_int(stmt_t*,int);const W*sqlite3_column_text16(stmt_t*,int);int64_t sqlite3_last_insert_rowid(db_t*);
static inline int imin(int a,int b){return a<b?a:b;}
static inline int imax(int a,int b){return a>b?a:b;}
static inline int clampi(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}

H LoadLibraryExW(const W*,H,D);
H ShellExecuteW(H,const W*,const W*,const W*,const W*,int);
H GetClipboardData(D);
size_t GlobalSize(H);
D GetClipboardSequenceNumber(void);
H GetForegroundWindow(void);
HR CoCreateInstance(const Guid*,H,D,const Guid*,H*);
HR VariantClear(void*);W *SysAllocString(const W*);
D SendInput(D,const void*,int);

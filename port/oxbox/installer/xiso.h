/*
XISO.H

Halo kept as an Xbox disc image on the hard drive (an "xiso": XDVDFS, usually with a launcher, an "attacher" default.xbe,
beside it), read in place as if it were a Halo folder: "F:\Games\Halo\Halo.iso\maps\a10.map" is that map inside the image.
The installer's file calls that read a Halo (CreateFileA, ReadFile, SetFilePointer, GetFileSize, CloseHandle, the
FindFirstFileA family, GetFileAttributes[Ex]A) go through here: a path inside a registered image is served from it (read
only), anything else is passed on as it is. xiso.c.
*/

#ifndef OXBOX_XISO_H
#define OXBOX_XISO_H

#include <windows.h>

/* path: a file ending in .iso; 1 if it's an Xbox disc image holding Halo (its default.xbe's title), and it's registered:
paths inside it are served from now on */
int xiso_halo_image(char const *path);
/* 1 if path is a registered image (a Halo "folder" read from a disc image) */
int xiso_is_image(char const *path);

HANDLE xiso_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition,
	DWORD flags, HANDLE template_file);
BOOL xiso_ReadFile(HANDLE file, LPVOID buffer, DWORD size, LPDWORD got, LPOVERLAPPED overlapped);
DWORD xiso_SetFilePointer(HANDLE file, LONG distance, PLONG distance_high, DWORD method);
DWORD xiso_GetFileSize(HANDLE file, LPDWORD size_high);
BOOL xiso_CloseHandle(HANDLE object);
HANDLE xiso_FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA found);
BOOL xiso_FindNextFileA(HANDLE find, LPWIN32_FIND_DATAA found);
BOOL xiso_FindClose(HANDLE find);
DWORD xiso_GetFileAttributesA(LPCSTR name);
BOOL xiso_GetFileAttributesExA(LPCSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID information);

#if !defined(OXBOX_XISO_INSIDE)
#define CreateFileA xiso_CreateFileA
#define ReadFile xiso_ReadFile
#define SetFilePointer xiso_SetFilePointer
#define GetFileSize xiso_GetFileSize
#define CloseHandle xiso_CloseHandle
#define FindFirstFileA xiso_FindFirstFileA
#define FindNextFileA xiso_FindNextFileA
#define FindClose xiso_FindClose
#define GetFileAttributesA xiso_GetFileAttributesA
#define GetFileAttributesExA xiso_GetFileAttributesExA
#endif

#endif

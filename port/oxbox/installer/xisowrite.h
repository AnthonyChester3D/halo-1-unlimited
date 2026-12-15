/*
XISOWRITE.H

An Xbox disc image (an "xiso": XDVDFS, the game partition only) of a Halo 1 Unlimited install folder, written on the
console, for the player to burn to a DVD or start with an ISO loader. The same image, byte for byte, as
tools/mkxiso.py makes of that folder: the same layout, the same fixed time, and the same files left out (this console's
own logs, caches and half-written files: xisowrite.c's left_out). xisowrite.c.
*/

#ifndef OXBOX_XISOWRITE_H
#define OXBOX_XISOWRITE_H

/* the split point: an image bigger than this is written as parts (<base>.1.iso, <base>.2.iso...), every part but the
last exactly this many bytes. FATX can't hold a file of 4 GiB or more; this is a whole number of 2048-byte sectors under
that. (tools/mkxiso.py has the same; tests build with a small one to see the parts made) */
#ifndef XISO_SPLIT_SIZE
#define XISO_SPLIT_SIZE 0xFFBF6000ull
#endif

/* what xiso_write returns when it didn't write the image */
#define XISO_WRITE_FAILED 1
#define XISO_WRITE_CANCELLED 2

/* called about every MB written (and at the start and the end): done of total bytes; nonzero cancels the image */
typedef int (*xiso_write_progress)(void *context, unsigned long long done, unsigned long long total);

/* the image's size in bytes (*total) and its files' count (*files, may be NULL) for folder ("F:\Games\Halo 1
Unlimited"), without writing it: 0 with them, else XISO_WRITE_FAILED and why in error (error_size bytes) */
int xiso_write_measure(char const *folder, unsigned long long *total, unsigned long *files, char *error, int error_size);

/* writes folder's image as out_base + ".iso" ("F:\Halo 1 Unlimited" -> "F:\Halo 1 Unlimited.iso"), or as
out_base + ".1.iso", ".2.iso"... when it's bigger than XISO_SPLIT_SIZE. Each part is written under a temporary name
(".tmp" after its own) and renamed when the whole image is written; older parts of out_base's that the new image
doesn't have are deleted then too. progress may be NULL. 0 when written; else XISO_WRITE_FAILED or
XISO_WRITE_CANCELLED, nothing of the new image left behind, and why in error (error_size bytes). */
int xiso_write(char const *folder, char const *out_base, xiso_write_progress progress, void *context, char *error,
	int error_size);

#endif

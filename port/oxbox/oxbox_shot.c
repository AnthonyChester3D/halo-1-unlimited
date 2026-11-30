/*
OXBOX_SHOT.C

(v1.240) Big screenshots: Black in a perf sweep's run or in the showcase screensaver (showcase.c showcase_screenshot)
saves the 3D view drawn three times its size each way, as a PNG in screenshots\ beside the XBE (1920 by 1440; a
widescreen view, drawn squeezed into 640 by 480, stretched to 2560 by 1440 as a TV shows it).

How: Bungie's big screenshots (main.c screenshot_render, render.c render_player_frame): the view drawn again as each of
3 x 3 tiles, each with the part of the view's frustum it covers, so it's real detail, not an enlargement (and models
count as three times their size on the screen, so they show their best levels of detail). Bungie's kept the whole
picture in memory (11 MB, more than a game has free); here each tile goes from the back buffer to a scratch file as
it's drawn, and the PNG is made from that file a row at a time, so the memory needed is small (v1.244: about 290 KB
with the section's code, SHOT_FREE_KB: zlib's deflate state ~37 KB, buffers ~185 KB), for the shot only. Both files
are written a whole SHOT_BUFFER block at a time (v1.244: odd-sized writes ran ~0.7 MB/s on a console's disk).

Its own XBE section, OXSHOT, with zlib's deflate (port/third_party/zlib's deflate.c and trees.c, link.ld), loaded for
the shot and unloaded after it (oxbox_sdk.c oxbox_big_screenshot): no game carries it. The game waits while it works
(seconds on a console); main.c leaves that time out of the game's clock and the perf log out of its frame.
*/

#include "cseries.h"
#include "cseries/cseries_windows.h"
#include "render/render.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/xbox/rasterizer_xbox.h"
#include "../third_party/zlib/zlib_prefixed.h"

#include <stdlib.h>
#include <string.h>

#define SHOT_TILES 4                 /* (tiles each way at most: render.c's tile_count, global_screenshot_size. 4 only
                                        with a 128 MB console's RAM (v1.246), else 3) */
#define SHOT_PIECE 0x10000           /* (a piece of a 128 MB console's RAM cache: oxbox_ram.c's RAM_PIECE) */
#define SHOT_LEVEL 1                 /* (deflate's, with Z_RLE: v1.241, was 4: a console's shot took ~10 s; on a
                                        filtered 2560x1440 shot RLE took half level 4's time, the file 0.5% bigger) */
#define SHOT_WINDOW_BITS 12          /* (v1.244, were 14 and 7: RLE looks one pixel back only. 12 and 5: deflate's
                                        memory 133 -> 37 KB, its time +12%, the file +0.3% (smaller windows slide
                                        often, each slide sweeping the hash table RLE never uses: 9 took 3x as long) */
#define SHOT_MEMORY_LEVEL 5
#define SHOT_BUFFER (32 * 1024)      /* (a reader's, and the scratch file's writer's: v1.242 64 KB, v1.244 32 KB) */
#define SHOT_SINK (32 * 1024)        /* (the PNG's writer's) */
#define SHOT_IDAT (16 * 1024)        /* (deflate's output: an IDAT chunk's) */
#define SHOT_LINE (2048 * 4 + 16)    /* (a row of the back buffer copied to ordinary memory, 16-byte aligned) */
#define SHOT_FREE_KB 360             /* (free memory wanted before a 3x3 shot: ~250 KB used. v1.242's 560 refused maps
                                        with ~500 KB free in a game: djw Alpha Onesimus, Spillway. v1.245: under it a
                                        2x2 shot (~205 KB used) from SHOT_FREE_KB - 40, the screen's own size (~165 KB)
                                        from SHOT_FREE_KB - 80; under that none) */

typedef float shot_vector __attribute__((vector_size(16)));

/* (v1.242: where a shot's time went, for its log line: GetTickCount milliseconds) */
static struct
{
	unsigned long draw, screen, write, read_back, compress, png_write;
} shot_times;

void platform_log(char const *format, ...);
unsigned long oxbox_free_kb(void);
int oxbox_widescreen(void);

/* (main.c's screenshot globals: their first field is the count of pages; render.c reads it as this too) */
extern short global_screenshot_count;
extern short global_screenshot_size;
/* (v1.246: a 128 MB console's RAM cache lends the picture its room: oxbox_ram.c ram_lend, NULL elsewhere) */
extern unsigned char **(*oxbox_ram_lend)(unsigned long bytes, long *count);
extern void (*oxbox_ram_lend_back)(void);

struct shot_reader
{
	unsigned long position;
	unsigned long have, used;
	byte *buffer;
};

/* (v1.244) a file written a whole buffer at a time (the last piece as it is), the time in *time */
struct shot_sink
{
	HANDLE file;
	unsigned char **pieces;              /* (v1.246: the picture in a 128 MB console's RAM, not the file: its pieces) */
	unsigned long position;              /* (where in them the next block goes) */
	byte *buffer;
	unsigned long size, used;
	boolean ok;
	unsigned long *time;
};

/* (v1.246) bytes in or out of the pieces of a 128 MB console's RAM at an offset */
static void shot_pieces_copy(
	unsigned char **pieces,
	unsigned long at,
	byte *bytes,
	unsigned long size,
	boolean out)
{
	while (size)
	{
		unsigned long piece = at / SHOT_PIECE, within = at % SHOT_PIECE, n = SHOT_PIECE - within;

		if (n > size)
			n = size;
		if (out)
			memcpy(bytes, pieces[piece] + within, n);
		else
			memcpy(pieces[piece] + within, bytes, n);
		bytes += n;
		at += n;
		size -= n;
	}
}

static void shot_sink_flush(
	struct shot_sink *sink)
{
	unsigned long put = 0, before = GetTickCount();

	if (sink->ok && sink->used && sink->pieces)
	{
		shot_pieces_copy(sink->pieces, sink->position, sink->buffer, sink->used, FALSE);
		sink->position += sink->used;
	}
	else if (sink->ok && sink->used)
		sink->ok = WriteFile(sink->file, sink->buffer, sink->used, &put, NULL) && put == sink->used;
	sink->used = 0;
	*sink->time += GetTickCount() - before;
}

static void shot_sink_put(
	struct shot_sink *sink,
	void const *data,
	unsigned long size)
{
	byte const *from = (byte const *)data;

	while (size && sink->ok)
	{
		unsigned long count = sink->size - sink->used < size ? sink->size - sink->used : size;

		memcpy(sink->buffer + sink->used, from, count);
		sink->used += count;
		from += count;
		size -= count;
		if (sink->used == sink->size)
			shot_sink_flush(sink);
	}
}

static void shot_put32(
	byte *p,
	unsigned long value)
{
	p[0] = (byte)(value >> 24);
	p[1] = (byte)(value >> 16);
	p[2] = (byte)(value >> 8);
	p[3] = (byte)value;
}

/* a PNG chunk: its length, its type, its data, the CRC of the type and the data */
static void shot_chunk(
	struct shot_sink *sink,
	char const *type,
	byte const *data,
	unsigned long size)
{
	byte head[8], tail[4];
	unsigned long crc;

	shot_put32(head, size);
	memcpy(head + 4, type, 4);
	crc = crc32(0, head + 4, 4);
	if (size)
		crc = crc32(crc, data, size);
	shot_put32(tail, crc);
	shot_sink_put(sink, head, 8);
	if (size)
		shot_sink_put(sink, data, size);
	shot_sink_put(sink, tail, 4);
}

/* the tile just drawn (the back buffer, once the graphics chip is done with it) to the scratch file, as rows of RGB
from the top */
static boolean shot_tile_save(
	struct shot_sink *sink,
	byte *line,
	long *width,
	long *height)
{
	D3DSurface *surface = NULL;
	D3DSURFACE_DESC description;
	D3DLOCKED_RECT locked;
	boolean saved = FALSE;
	unsigned long started = GetTickCount(), writing = sink->time ? *sink->time : 0;

	if (IDirect3DDevice8_GetBackBuffer(global_d3d_device, 0, D3DBACKBUFFER_TYPE_MONO, &surface) < 0 || !surface)
		return FALSE;
	IDirect3DSurface8_GetDesc(surface, &description);
	if (description.Size == description.Width * description.Height * 4 && description.Width <= 2048 &&
		(*width == 0 || (*width == (long)description.Width && *height == (long)description.Height)) &&
		IDirect3DSurface8_LockRect(surface, &locked, NULL, D3DLOCK_TILED | D3DLOCK_READONLY) >= 0 && locked.pBits)
	{
		long x, y;

		*width = (long)description.Width;
		*height = (long)description.Height;
		for (y = 0; y < *height && sink->ok; y++)
		{
			byte const *source = (byte const *)locked.pBits + y * locked.Pitch;
			byte *out = line;

			/* (v1.242: the back buffer is memory the processor doesn't cache, where each read is slow: read byte by
			byte, a console spent ~8 s on a shot's 9 tiles. The row is copied first, 16 bytes a read, then made RGB
			in place) */
			if (!((unsigned long)source & 15))
			{
				shot_vector const volatile *from = (shot_vector const volatile *)source;
				shot_vector *to = (shot_vector *)line;
				long k, vectors = *width * 4 / 16;

				for (k = 0; k < vectors; k++)
					to[k] = from[k];
				for (k = vectors * 16; k < *width * 4; k++)
					line[k] = source[k];
				source = line;
			}
			for (x = 0; x < *width; x++, source += 4, out += 3)
			{
				byte blue = source[0], green = source[1], red = source[2];

				out[0] = red;
				out[1] = green;
				out[2] = blue;
			}
			shot_sink_put(sink, line, (unsigned long)(*width * 3));
		}
		saved = sink->ok;
		IDirect3DSurface8_UnlockRect(surface);
	}
	IDirect3DSurface8_Release(surface);
	shot_times.screen += GetTickCount() - started - (*sink->time - writing);
	return saved;
}

/* the next size bytes of a tile in the scratch file (each tile its own reader, from its own place in the file) */
static boolean shot_read(
	struct shot_reader *reader,
	HANDLE file,
	unsigned char **pieces,
	byte *out,
	unsigned long size)
{
	if (pieces)
	{
		unsigned long before = GetTickCount();

		shot_pieces_copy(pieces, reader->position, out, size, TRUE);
		reader->position += size;
		shot_times.read_back += GetTickCount() - before;
		return TRUE;
	}
	while (size)
	{
		unsigned long count;

		if (reader->used == reader->have)
		{
			unsigned long got = 0, before = GetTickCount();
			BOOL read;

			SetFilePointer(file, (LONG)reader->position, NULL, FILE_BEGIN);
			read = ReadFile(file, reader->buffer, SHOT_BUFFER, &got, NULL);
			shot_times.read_back += GetTickCount() - before;
			if (!read || !got)
				return FALSE;
			reader->position += got;
			reader->have = got;
			reader->used = 0;
		}
		count = reader->have - reader->used < size ? reader->have - reader->used : size;
		memcpy(out, reader->buffer + reader->used, count);
		reader->used += count;
		out += count;
		size -= count;
	}
	return TRUE;
}

/* a row filtered as PNG's Paeth filter (type 4) has it, from the row above */
static void shot_paeth(
	byte *filtered,
	byte const *row,
	byte const *above,
	long bytes)
{
	long i;

	filtered[0] = 4;
	for (i = 0; i < bytes; i++)
	{
		long a = i >= 3 ? row[i - 3] : 0, b = above[i], c = i >= 3 ? above[i - 3] : 0;
		long p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;

		filtered[i + 1] = (byte)(row[i] - (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
	}
}

/* the PNG from the scratch file's tiles (each width by height): rows across the tiles, stretched to out_width */
static boolean shot_png(
	HANDLE scratch,
	unsigned char **pieces,
	struct shot_sink *sink,
	byte *readers_memory,
	byte *idat,
	long width,
	long height,
	long out_width,
	long tiles,
	unsigned long *bytes)
{
	static byte const signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	struct shot_reader readers[SHOT_TILES];   /* (tiles of them used) */
	long row_bytes = out_width * 3, source_bytes = width * 3 * tiles, y, x;
	byte *rows = (byte *)malloc((size_t)(source_bytes + 3 * row_bytes + 1));
	byte *source, *row, *above, *filtered;
	byte header[13];
	z_stream z;
	boolean ok = TRUE;
	int result;

	if (!rows)
		return FALSE;
	source = rows;
	row = source + source_bytes;
	above = row + row_bytes;
	filtered = above + row_bytes;
	memset(above, 0, (size_t)row_bytes);
	memset(&z, 0, sizeof(z));
	if (deflateInit2(&z, SHOT_LEVEL, Z_DEFLATED, SHOT_WINDOW_BITS, SHOT_MEMORY_LEVEL, Z_RLE) != Z_OK)
	{
		free(rows);
		return FALSE;
	}
	shot_put32(header, (unsigned long)out_width);
	shot_put32(header + 4, (unsigned long)(height * tiles));
	header[8] = 8;      /* (8 bits a channel) */
	header[9] = 2;      /* (RGB) */
	header[10] = header[11] = header[12] = 0;
	shot_sink_put(sink, signature, sizeof(signature));
	shot_chunk(sink, "IHDR", header, sizeof(header));
	z.next_out = idat;
	z.avail_out = SHOT_IDAT;
	for (y = 0; ok && sink->ok && y < height * tiles; y++)
	{
		byte *swap;

		/* (a band of tiles begun: each tile's reader at its start) */
		if (y % height == 0)
		{
			for (x = 0; x < tiles; x++)
			{
				readers[x].position = (unsigned long)(((y / height) * tiles + x) * height * width * 3);
				readers[x].have = readers[x].used = 0;
				readers[x].buffer = readers_memory ? readers_memory + x * SHOT_BUFFER : NULL;
			}
		}
		for (x = 0; ok && x < tiles; x++)
			ok = shot_read(&readers[x], scratch, pieces, source + x * width * 3, (unsigned long)(width * 3));
		if (!ok)
			break;
		if (out_width == width * tiles)
		{
			memcpy(row, source, (size_t)row_bytes);
		}
		else
		{
			/* (stretched across, each pixel between the two nearest: 16.16 fixed point) */
			unsigned long step = ((unsigned long)(width * tiles - 1) << 16) / (unsigned long)(out_width - 1);
			unsigned long at = 0;

			for (x = 0; x < out_width; x++, at += step)
			{
				long from = (long)(at >> 16), next = from + 1 < width * tiles ? from + 1 : from, k;
				unsigned long f = at & 0xFFFF;

				for (k = 0; k < 3; k++)
				{
					row[x * 3 + k] = (byte)((source[from * 3 + k] * (0x10000 - f) + source[next * 3 + k] * f +
						0x8000) >> 16);
				}
			}
		}
		shot_paeth(filtered, row, above, row_bytes);
		z.next_in = filtered;
		z.avail_in = (uInt)(row_bytes + 1);
		while (ok && z.avail_in)
		{
			unsigned long before = GetTickCount();
			int result_now = deflate(&z, Z_NO_FLUSH);

			shot_times.compress += GetTickCount() - before;
			if (result_now == Z_STREAM_ERROR)
				ok = FALSE;
			else if (!z.avail_out)
			{
				shot_chunk(sink, "IDAT", idat, SHOT_IDAT);
				z.next_out = idat;
				z.avail_out = SHOT_IDAT;
			}
		}
		swap = above;
		above = row;
		row = swap;
	}
	while (ok && sink->ok)
	{
		result = deflate(&z, Z_FINISH);
		if (result == Z_STREAM_ERROR)
		{
			ok = FALSE;
			break;
		}
		if (!z.avail_out || result == Z_STREAM_END)
		{
			shot_chunk(sink, "IDAT", idat, SHOT_IDAT - z.avail_out);
			z.next_out = idat;
			z.avail_out = SHOT_IDAT;
		}
		if (result == Z_STREAM_END)
			break;
	}
	*bytes = z.total_out;
	deflateEnd(&z);
	free(rows);
	if (ok)
	{
		shot_chunk(sink, "IEND", NULL, 0);
		shot_sink_flush(sink);
	}
	return ok && sink->ok;
}

/* the shot: TRUE when the PNG was saved (oxbox_sdk.c oxbox_big_screenshot, with this section loaded; main.c's
screenshot_render's windows, the map's key for the file's name) */
int oxbox_shot_take(
	struct render_window *windows,
	char const *key)
{
	char path[96], scratch_path[48], leaf[24], drive = 'D';
	char const *from = key;
	byte *buffers = NULL, *line, *png_buffer, *idat;
	HANDLE scratch, file;
	SYSTEMTIME time;
	point2d page, index;
	struct shot_sink sink;
	unsigned char **pieces = NULL;
	long width = 0, height = 0, out_width, k, tiles, piece_count = 0;
	unsigned long started = GetTickCount(), drawn = 0, bytes = 0, free_kb = oxbox_free_kb();
	boolean saved = FALSE;

	for (k = 0; key[k]; k++)
		if (key[k] == '/' || key[k] == '\\')
			from = key + k + 1;
	for (k = 0; from[k] && k < (long)sizeof(leaf) - 4; k++)
		leaf[k] = strchr("<>:\"|?*+, ", from[k]) ? '_' : from[k];
	leaf[k] = 0;
	if (!CreateDirectoryA("D:\\screenshots", NULL) && GetFileAttributesA("D:\\screenshots") == (DWORD)-1)
	{
		drive = 'T';
		CreateDirectoryA("T:\\screenshots", NULL);
	}
	GetSystemTime(&time);
	_snprintf(path, sizeof(path), "%c:\\screenshots\\%s_%02d-%02d%02d%02d.png", drive, leaf, time.wDay, time.wHour,
		time.wMinute, time.wSecond);
	path[sizeof(path) - 1] = 0;
	_snprintf(scratch_path, sizeof(scratch_path), "%c:\\screenshots\\screenshot.tmp", drive);
	scratch_path[sizeof(scratch_path) - 1] = 0;
	/* (one block: the readers, one a tile across (the first the scratch file's writer meanwhile), the PNG's writer,
	deflate's output, a row of the screen. v1.245: as many tiles each way as the free memory allows, 3 to 1) */
#if defined(OXBOX_SHOT_TEST_FREE)
	/* (lab: shots as with OXBOX_SHOT_TEST_FREE KB free: 330 2x2, 290 the screen's size, 230 none. A fixed value: this
	section's statics start again at every shot, as it's loaded for each) */
	free_kb = OXBOX_SHOT_TEST_FREE;
#endif
	/* (v1.246: a 128 MB console's RAM cache lends the picture's room, 4x4 tiles if it can, else 3x3: no scratch file,
	and no shortage of memory) */
	if (oxbox_ram_lend && global_d3d_device)
	{
		D3DSurface *surface = NULL;
		D3DSURFACE_DESC description;

		if (IDirect3DDevice8_GetBackBuffer(global_d3d_device, 0, D3DBACKBUFFER_TYPE_MONO, &surface) >= 0 && surface)
		{
			IDirect3DSurface8_GetDesc(surface, &description);
			IDirect3DSurface8_Release(surface);
			for (tiles = SHOT_TILES; tiles >= 3 && !pieces; tiles--)
			{
				pieces = oxbox_ram_lend((unsigned long)(tiles * tiles) * description.Width * description.Height * 3,
					&piece_count);
				if (pieces && (buffers = (byte *)malloc(SHOT_BUFFER + SHOT_SINK + SHOT_IDAT + SHOT_LINE)) == NULL)
				{
					oxbox_ram_lend_back();
					pieces = NULL;
				}
				if (pieces)
					break;
			}
		}
	}
	if (!pieces)
	{
		tiles = free_kb >= SHOT_FREE_KB ? 3 : free_kb >= SHOT_FREE_KB - 40 ? 2 : free_kb >= SHOT_FREE_KB - 80 ? 1 : 0;
		for (; global_d3d_device && tiles > 0; tiles--)
		{
			if ((buffers = (byte *)malloc(tiles * SHOT_BUFFER + SHOT_SINK + SHOT_IDAT + SHOT_LINE)) != NULL)
				break;
		}
	}
	if (!buffers)
	{
		platform_log("screenshot: not taken: %lu KB free (%d wanted)", free_kb, SHOT_FREE_KB - 80);
		global_screenshot_count = 0;
		return 0;
	}
	png_buffer = buffers + (pieces ? 1 : tiles) * SHOT_BUFFER;
	idat = png_buffer + SHOT_SINK;
	line = (byte *)(((unsigned long)(idat + SHOT_IDAT) + 15) & ~15ul);

	/* the tiles, left to right, top to bottom (render.c: index y 0 the top), into the scratch file */
	global_screenshot_size = (short)tiles;
	page.x = page.y = 0;
	memset(&shot_times, 0, sizeof(shot_times));
	scratch = pieces ? INVALID_HANDLE_VALUE : CreateFileA(scratch_path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
		CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	sink.file = scratch;
	sink.pieces = pieces;
	sink.position = 0;
	sink.buffer = buffers;
	sink.size = SHOT_BUFFER;
	sink.used = 0;
	sink.ok = pieces || scratch != INVALID_HANDLE_VALUE;
	sink.time = &shot_times.write;
	saved = sink.ok;
	for (index.y = 0; saved && index.y < tiles; index.y++)
	{
		for (index.x = 0; saved && index.x < tiles; index.x++)
		{
			unsigned long before = GetTickCount();

			render_frame(windows, 1, &page, &index, NULL, 0.0f);
			IDirect3DDevice8_KickPushBuffer(global_d3d_device);
			while (IDirect3DDevice8_IsBusy(global_d3d_device))
				;
			shot_times.draw += GetTickCount() - before;
			saved = shot_tile_save(&sink, line, &width, &height);
		}
	}
	shot_sink_flush(&sink);
	saved = saved && sink.ok;
	/* (the frame as it was, to be shown: the view whole again, the showcase's text over it) */
	global_screenshot_count = 0;
	render_frame(windows, 1, NULL, NULL, NULL, 0.0f);
	drawn = GetTickCount() - started;
#if defined(OXBOX_SHOT_TEST_SLEEP)
	/* (lab: a console's longer shot, OXBOX_SHOT_TEST_SLEEP milliseconds more, for the connections' keep-alive) */
	Sleep(OXBOX_SHOT_TEST_SLEEP);
#endif

	/* the PNG */
	if (saved)
	{
		out_width = oxbox_widescreen() ? (width * tiles * 4 + 2) / 3 : width * tiles;
		file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		saved = file != INVALID_HANDLE_VALUE;
		if (saved)
		{
			sink.file = file;
			sink.pieces = NULL;
			sink.buffer = png_buffer;
			sink.size = SHOT_SINK;
			sink.used = 0;
			sink.ok = TRUE;
			sink.time = &shot_times.png_write;
			saved = shot_png(scratch, pieces, &sink, pieces ? NULL : buffers, idat, width, height, out_width, tiles,
				&bytes);
			CloseHandle(file);
			if (!saved)
				DeleteFileA(path);
		}
		if (saved)
		{
			platform_log("screenshot: %s, %ld by %ld (%ldx%ld tiles%s), %lu KB: tiles %lu ms (drawn %lu, read from the "
				"screen %lu, written %lu), PNG %lu ms (scratch read %lu, compressed %lu, written %lu) (%lu KB free before)",
				path, out_width, height * tiles, tiles, tiles, pieces ? ", in RAM" : "", bytes / 1024, drawn,
				shot_times.draw, shot_times.screen,
				shot_times.write, GetTickCount() - started - drawn, shot_times.read_back, shot_times.compress,
				shot_times.png_write, free_kb);
		}
	}
	if (!saved)
		platform_log("screenshot: %s wasn't saved (%lu KB free before)", path, free_kb);
	if (scratch != INVALID_HANDLE_VALUE)
	{
		CloseHandle(scratch);
		DeleteFileA(scratch_path);
	}
	if (pieces)
		oxbox_ram_lend_back();
	free(buffers);
	return saved ? 1 : 0;
}

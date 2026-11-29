/* screen.h: the installer's text screen: 72 x 27 characters (8 x 16, nxdk's unscii font) in colour, drawn straight
into the framebuffer, only the characters that changed */
#ifndef OXBOX_SCREEN_H
#define OXBOX_SCREEN_H

#define SCREEN_COLUMNS 72
#define SCREEN_ROWS 27
/* the spinner's corner, bottom right (screen_spinner): the log is written beside it */
#define SCREEN_SPINNER_COLUMNS 20
#define SCREEN_SPINNER_ROWS 12

#define COLOUR_BLACK 0x000000
#define COLOUR_WHITE 0xE8E8E8
#define COLOUR_GREY 0x8C8C8C
#define COLOUR_DIM 0x5A5A5A
#define COLOUR_GREEN 0x50E060
#define COLOUR_YELLOW 0xF0D050
#define COLOUR_RED 0xFF6060
#define COLOUR_BAR 0x1C3A6E

void screen_init(void);
void screen_clear(void);
/* text at (row, column), cut at the screen's edge; returns the column after it */
int screen_text(int row, int column, unsigned long colour, char const *format, ...);
/* a row's background (the selection bar), and its text cleared */
void screen_row(int row, unsigned long background);
/* a picture (width x height pixels, 0x00RRGGBB) over the text from (row, column)'s top left, up from the next
screen_show until screen_clear or screen_picture(..., NULL) */
void screen_picture(int row, int column, int width, int height, unsigned long const *pixels);
/* a span of a row's cells given a background (a selection bar on part of a row), their text kept */
void screen_shade(int row, int column, int width, unsigned long background);
/* draws what changed */
void screen_show(void);
/* the spinner in the bottom right corner, which moves on its own (a thread) while the installer works: on, or off
(its corner then shows the screen's own text again) */
void screen_spinner(int on);
/* the time the spinner has spent drawing so far, in ms (an upper bound: it counts the times it was interrupted) */
unsigned long screen_spinner_busy_ms(void);
/* the screen blanked (the video encoder's output, not a picture in memory) while the console starts the next XBE,
whose Direct3D shows the screen again at its first frame */
void screen_hand_over(void);

#endif

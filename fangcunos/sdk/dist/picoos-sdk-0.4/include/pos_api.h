/*
 * pos_api: everything an app loaded from the TF card can call (M2 spec §7).
 *
 * Contract header, written by the acceptance side. API version 0.4.
 *
 * An app is an ELF file whose entry is
 *
 *     int app_main(int argc, char* argv[]);   // argv[0] is the app id
 *
 * It runs in its own thread and owns one full-screen canvas. Its symbols are
 * resolved against api_symbols.csv only: the functions below, the pos_ui.h drawing
 * functions and a short list of C library functions (memcpy, snprintf, sinf, ...).
 * Anything else fails to load.
 *
 * Keys (API 0.2, M2.3 spec): the three keys below the screen are
 *   left   = BACK. A short press is delivered as PosEventBack: go back one step
 *            (close a dialog, leave a sub-page). At the app's top level, Back means
 *            "leave": return from app_main. A long press is PosEventKeyLong with
 *            PosKeyLeft, free for the app.
 *   middle = HOME. Always the system's: closes the app and returns to the desktop
 *            (short and long press alike). Apps never receive it.
 *   right  = the app's own key. Short and long press arrive as PosEventKeyShort /
 *            PosEventKeyLong with PosKeyRight. The system gives it no meaning.
 * The power key locks the device (short) or shuts it down (long).
 *
 * Exit: when the system wants the app to close it delivers PosEventExit and
 * pos_app_exit_requested() turns true. Return from app_main within 3 seconds. An
 * app that does not is ended by restarting the device, which loses unsaved work.
 *
 * Version 0.x is a preview: minor versions may still change things.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_API_VERSION_MAJOR 0
#define POS_API_VERSION_MINOR 4

/* ---- Events ---- */

typedef enum {
    PosEventNone = 0,
    PosEventTouchDown = 1,   ///< finger down on the screen area, x / y set
    PosEventTouchMove = 2,   ///< finger moved (at least 4 px since the last move, at most 30 per second)
    PosEventTouchUp = 3,     ///< finger lifted, x / y = last position
    PosEventKeyShort = 4,    ///< key released before the long-press time, key set
    PosEventKeyLong = 5,     ///< key held for 600 ms (sent once, while still held), key set
    PosEventExit = 6,        ///< the system asks the app to close: return from app_main
    PosEventResume = 7,      ///< the device woke from a lock; the system has already repainted the canvas
    PosEventBack = 8,        ///< API 0.2: left key short press. Go back one step; at the top level, return from app_main
} PosEventType;

typedef enum {
    PosKeyNone = 0,
    PosKeyLeft = 1,          ///< only in PosEventKeyLong; its short press is PosEventBack
    PosKeyRight = 3,         ///< the app's own key: PosEventKeyShort and PosEventKeyLong. 2 is the middle key, which apps never receive
} PosKey;

typedef struct {
    uint8_t type;            ///< PosEventType
    uint8_t key;             ///< PosKey, for key events
    int16_t x;               ///< touch events: logical coordinates
    int16_t y;
    uint16_t reserved;       ///< 0
    uint32_t time_ms;        ///< pos_app_millis() when the event happened
} PosEvent;

#ifndef __cplusplus
_Static_assert(sizeof(PosEvent) == 12, "PosEvent is part of the ABI");
#endif

/// Wait for the next event. False on timeout (timeout_ms = 0 polls,
/// POS_APP_FOREVER waits for ever). Touch moves are dropped first when the app
/// falls behind; downs, ups, keys and Exit are never dropped.
bool pos_app_next_event(PosEvent* event, uint32_t timeout_ms);
#define POS_APP_FOREVER 0xFFFFFFFFu

/// True once the system has asked the app to close.
bool pos_app_exit_requested(void);

/* ---- Screen ---- */

typedef enum {
    PosRefreshAuto = 0,      ///< let the system choose (currently: Page)
    PosRefreshFast = 1,      ///< black and white only, fast, partial, leaves ghosting; use `area`
    PosRefreshPage = 2,      ///< 16 grays, whole screen
    PosRefreshFull = 3,      ///< 16 grays, whole screen, clears ghosting (slow, flashes)
} PosRefresh;

/// The app's full-screen canvas (684 x 1216, white at start). Same pointer for the
/// whole run; draw on it from the app thread only.
PosCanvas* pos_app_canvas(void);

/// Show the canvas on the panel. `area` is used by PosRefreshFast only (NULL means
/// the whole screen). Returns 0 on success, negative on error. While the app is not
/// on screen (the device is locking) this returns 0 and shows nothing; the system
/// repaints the canvas when the app is back. The first update after start is
/// always done as Full. Blocks until the panel has finished (about 0.25 to 0.5 s).
int pos_app_update(PosRefresh mode, const PosRect* area);

/* ---- Time and misc ---- */

/// Milliseconds since boot.
uint32_t pos_app_millis(void);
void pos_app_sleep_ms(uint32_t ms);
/// Wall-clock time; false (and *unix_sec untouched) if the clock was never set.
bool pos_app_time(uint32_t* unix_sec);
/// Hardware random number.
uint32_t pos_app_random(void);
/// One line to the serial log, prefixed with the app id. printf format, at most
/// 200 characters.
void pos_app_log(const char* format, ...) __attribute__((format(printf, 1, 2)));
/// This app's id (the manifest "id").
const char* pos_app_id(void);

/* ---- Dialog (API 0.3, M3 spec §3) ---- */

typedef enum {
    PosDialogCancel = 0,     ///< cancel button, left key (Back), or the system asked the app to close
    PosDialogOk = 1,         ///< the OK button
} PosDialogResult;

/// Modal box in the middle of the screen, drawn by the system in the system style.
/// `title` (one line) and `body` (up to 4 lines, wrapped) may be NULL. `ok_label` is
/// required (at most 6 characters shown); `cancel_label` NULL gives a one-button
/// notice. Call from the app thread only. Blocks until the user answers:
///   - tap a button;
///   - left key short press (Back) = Cancel (= OK for a one-button notice);
///   - right key and touches outside the box are ignored;
///   - the middle key / a lock to soft sleep / shutdown deliver Exit: the dialog
///     returns PosDialogCancel and pos_app_exit_requested() is true.
/// The canvas pixels under the box are saved and put back, and the screen is
/// refreshed (Page) before it returns, so the app does not need to redraw. Events
/// arriving while it is open are consumed by the dialog. Returns PosDialogResult.
int pos_app_dialog(const char* title, const char* body, const char* ok_label, const char* cancel_label);

/* ---- Sound (API 0.3, M3 spec §6) ----
 * The buzzer plays one square-wave tone at a time (70..6000 Hz, no volume control).
 * Calls return at once; a sound thread plays the notes. Everything is silent while
 * the user has sound turned off in the settings. The app's sound stops when the
 * app ends. */

typedef struct {
    uint16_t freq_hz;        ///< 0 = rest
    uint16_t ms;             ///< 10..2000
} PosNote;

#ifndef __cplusplus
_Static_assert(sizeof(PosNote) == 4, "PosNote is part of the ABI");
#endif

/// One tone. Replaces whatever this app was playing. 0 on success, negative on error.
int pos_app_beep(uint32_t freq_hz, uint32_t ms);
/// A melody of up to 256 notes (copied; the array may be freed after the call).
/// Replaces whatever this app was playing. 0 on success, negative on error.
int pos_app_play(const PosNote* notes, int count);
/// Stop this app's sound.
void pos_app_sound_stop(void);

/* ---- Files (API 0.4, M5 spec §3) ----
 * An app sees three roots on the card and nothing else:
 *   "name.txt", "sub/name.txt"   its own data directory, read and write. Kept when the
 *                                app is updated; created on first use.
 *   "app:name.png"               its own install directory, read only.
 *   "shared:book.txt"            the shared directory, read and write. Needs
 *                                "permissions": ["files.shared"] in the manifest,
 *                                PosFileErrDenied otherwise.
 * Paths: at most POS_FILE_PATH_MAX bytes; segments of 1..63 bytes separated by '/';
 * no leading or trailing '/', no "." or ".." segment, none of \ : * ? " < > | and no
 * control characters (':' only in the prefix). "" is the root itself and is accepted
 * by pos_dir_open and pos_file_stat only.
 * At most 4 files and 1 directory open at a time. Everything left open is closed when
 * the app ends. Call from the app thread only.
 * Every function returns a PosFileErr (0 or negative) unless it says otherwise. */

typedef enum {
    PosFileOk = 0,
    PosFileErrArg = -1,       ///< NULL pointer, bad handle, bad flags, size over 1 MB
    PosFileErrPath = -2,      ///< the path breaks the rules above
    PosFileErrDenied = -3,    ///< write to "app:", or "shared:" without the permission
    PosFileErrNotFound = -4,
    PosFileErrExists = -5,    ///< mkdir or rename onto an existing name; remove of a non-empty directory
    PosFileErrTooMany = -6,   ///< 4 files / 1 directory already open
    PosFileErrNoSpace = -7,   ///< the card is full
    PosFileErrIo = -8,        ///< any other file system error
    PosFileErrNoCard = -9,    ///< no card, or it was removed
} PosFileErr;

#define POS_FILE_PATH_MAX 127
#define POS_FILE_IO_MAX (1024u * 1024u)   ///< most bytes in one read or write

#define POS_FILE_READ 0x01u
#define POS_FILE_WRITE 0x02u
#define POS_FILE_CREATE 0x04u    ///< with WRITE: create the file if it is missing
#define POS_FILE_TRUNC 0x08u     ///< with WRITE: empty the file on open
#define POS_FILE_APPEND 0x10u    ///< with WRITE: every write goes to the end

#define POS_SEEK_SET 0
#define POS_SEEK_CUR 1
#define POS_SEEK_END 2

typedef struct {
    uint32_t size;           ///< bytes; 0 for a directory
    uint32_t mtime;          ///< unix seconds (local time, as pos_app_time), 0 if unknown
    uint8_t is_dir;
    uint8_t reserved[3];     ///< 0
} PosFileStat;

typedef struct {
    char name[64];           ///< one path segment, NUL-terminated
    uint32_t size;
    uint8_t is_dir;
    uint8_t reserved[3];     ///< 0
} PosDirEntry;

#ifndef __cplusplus
_Static_assert(sizeof(PosFileStat) == 12, "PosFileStat is part of the ABI");
_Static_assert(sizeof(PosDirEntry) == 72, "PosDirEntry is part of the ABI");
#endif

/// Open a file. `flags`: POS_FILE_READ and / or POS_FILE_WRITE, plus CREATE / TRUNC /
/// APPEND with WRITE. Missing parent directories under the data root are not created
/// (use pos_file_mkdir). Returns a handle >= 0, or a PosFileErr.
int pos_file_open(const char* path, uint32_t flags);
int pos_file_close(int file);
/// Returns the number of bytes read (0 at the end of the file), or a PosFileErr.
int pos_file_read(int file, void* buf, uint32_t size);
/// Returns the number of bytes written (less than `size` only when the card filled
/// up), or a PosFileErr.
int pos_file_write(int file, const void* buf, uint32_t size);
/// Returns the new position from the start of the file, or a PosFileErr.
int pos_file_seek(int file, int32_t offset, int whence);
/// Write buffered data to the card.
int pos_file_sync(int file);
int pos_file_stat(const char* path, PosFileStat* out);
/// Remove a file or an empty directory.
int pos_file_remove(const char* path);
/// Rename or move inside one root (both paths need the same prefix).
int pos_file_rename(const char* from, const char* to);
/// Create one directory; its parent must exist.
int pos_file_mkdir(const char* path);

/// Open a directory for listing. Returns a handle >= 0, or a PosFileErr.
int pos_dir_open(const char* path);
/// Next entry: 1 and *out filled, 0 at the end, or a PosFileErr. Order is the file
/// system's. Names longer than 63 bytes are skipped.
int pos_dir_next(int dir, PosDirEntry* out);
int pos_dir_close(int dir);

/// Free space on the card in KB.
int pos_file_free_kb(uint32_t* out);

/* malloc / calloc / realloc / free are available and come from the app's own heap
 * (manifest heap_kb, default 512 KB). Everything left allocated is released when
 * the app ends. */

#ifdef __cplusplus
}
#endif

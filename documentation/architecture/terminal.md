# Console and terminal behavior

Mangrove currently provides one framebuffer-backed system console. The kernel
maintains a text-cell ring and renders it with the embedded PSF2 Unscii bitmap
asset. Screen dimensions derive from the UEFI framebuffer and selected font metrics; the
visible text grid is bounded to 256 columns and 512 rows, matching the
two 512-row cell stores. A framebuffer too small for the text margins still
uses a one-cell logical grid, and a taller framebuffer clips the visible grid
to the ring capacity. Scrolling advances the ring, copies retained framebuffer
rows, and renders newly exposed rows; a full-viewport scroll redraws the grid.
Cursor blinking and batched presentation run in normal scheduled context.

The cursor is an inverted glyph overlay in the pixel backbuffer, never part
of a stored text cell. Starting the outermost update restores its underlying
glyph and colors before changing the logical cursor or ring origin. Cursor
APIs inside that update change the desired position and visibility without
painting an intermediate overlay. Deferred scrolling can leave logical rows
ahead of the pixel layout: the cursor remains unpainted until presentation
has copied the rows and cleared the pending scroll. Presentation then draws
the final cursor once. The blink worker leaves pending output to the
presentation worker, so cursor pixels cannot become copied scroll content.

Dirty tracking records a horizontal pixel span for each changed screen row
and flushes adjacent rows together when their spans match. Glyph and cursor
updates copy their affected cells rather than the full row. Identical glyphs
with identical colors are not rasterized again. Full-row clears and scrolling
still invalidate their complete affected rows. Updating a cursor row and the
bottom status row does not copy unchanged rows between them. This matters because presentation holds the
IRQ-safe terminal lock: unnecessary large copies can delay USB completion
processing and leave a key release behind queued host typematic reports.
Full redraws and viewport scrolling still require larger copies; presentation
does not guarantee a fixed maximum interrupt-disabled duration.

The permanent GOP mapping uses the [framebuffer cache policy](memory.md) to
select WC only for a validated aperture, with strict UC fallback. The rendering
and locking model is unchanged. A framebuffer flush issues SFENCE after its WC
stores, before presentation completes or the terminal lock is released. There
is one fence per copied region, not per glyph/pixel; UC flushes need none.
The initial VRAM snapshot and direct-render fallback order preceding WC stores
against framebuffer reads with MFENCE. This also covers a failed RAM-backbuffer
allocation. Cursor overlays, pending-scroll handling and dirty spans retain
their existing ownership and invalidation rules.

The cursor starts disabled during kernel startup. Terminal writes and clears
preserve that state, so noninteractive boot output cannot reveal it. The
interactive line editor enables the cursor when its prompt is ready. Login's
cooked input helper flushes the prompt, ends any open console transaction, and
then enables the cursor immediately before its first blocking read. Fullscreen
applications manage visibility through the same terminal API and restore the
saved normal-screen cursor state when they leave the alternate screen.

The system console uses native Unscii 8x16 PSF2 glyphs. Physical X250 visual
qualification used the loader-selected 1366x768 GOP mode. With the 10-pixel
horizontal and vertical margins and two-pixel row spacing, that mode provides a
168-column by 41-row grid. A 1920x1080 mode provides 237 columns by 58 rows.
The grid follows the actual active GOP dimensions and scan-line pitch reported
in `BOOT_INFO`; the hardware-independent mode-selection policy is described
in [boot flow](boot.md). Shoot, Reed, kernel output, and other terminal
clients query the same grid and render through this console. Glyphs are never
scaled to change the cell size.

Opt-in boot tracing records events independently of framebuffer presentation.
Once the terminal and console are ready, the bounded final report is appended
to the ordinary console ring with status colors in one presentation batch.
Those lines therefore share the normal font metrics, wrapping, scrolling, and
scrollback. Trace recording and persistent MGFS diagnostics do not own a second
display position. Before the normal console is available, events remain
bounded in memory; the fixed panic summary retains a direct framebuffer path
because panic handling cannot safely depend on terminal locks or workers.

Keyboard input supports USB HID and an optional native i8042 keyboard port.
Early `keyboard_init()` initializes logical input state without touching either
i8042 port. After ACPI, the monotonic clock and I/O APIC are ready, and before
CPU interrupts are enabled, the native driver checks the FADT's i8042 presence
flag when available. Older firmware without that flag uses a bounded legacy
probe. An absent controller, failed port test, command/ACK timeout or unavailable
IRQ route leaves PS/2 unavailable without failing USB-only boot. The exact
initialization result is retained in the kernel boot log.

The driver disables keyboard scanning during setup, selects keyboard Set 2,
enables i8042 translation and verifies the controller configuration, then
enables scanning and IRQ1. Its decoder therefore consumes **translated Set 1**
bytes, not physical Set 2 bytes. Setup waits use interrupt-independent monotonic
deadlines (100 ms per wait) and an additional finite polling bound; RESEND is
limited to three sends per command byte. No controller reset/self-test, AUX
clock enable/disable or mouse commands are issued. The controller has one
shared output buffer: initialization retires stale data from both ports and
skips AUX data while awaiting keyboard/controller replies. AUX bytes are
never interpreted as ACKs or scancodes.

The shared receiver owns IRQ1 (vector 0x21) and IRQ12 (vector 0x27), routed
through the ACPI ISA overrides to the same BSP APIC. Both controller receive
interrupts are enabled only after their handlers/routes are installed. AUX
clock state and mouse protocol are preserved. Either handler drains already
available bytes from the shared output buffer, up to 32 per invocation,
without waiting. AUX data has no native input consumer and is discarded;
leaving it unconsumed could obstruct later keyboard bytes. There is no native
touchpad/pointer input support in this path.

Make/break state tracks independent left/right
modifiers, lock transitions and hardware typematic repeats. E0 navigation,
Print Screen's fake shifts and Pause's E1 sequence are decoded separately.
Keyboard parity/timeout errors reset decoder state. The common IRQ dispatcher
acknowledges each delivered IRQ through the local APIC before preemption;
both legacy PICs remain masked.
PS/2 uses hardware typematic, so the USB software repeat timer does not create
a second repeat stream. PS/2 lock state is logical; its LEDs are cleared during
setup but runtime PS/2 LED updates are not implemented. USB LED updates continue
through the existing nonblocking transport sink.

The normal input path turns keyboard text into UTF-8 bytes in a bounded
console queue. Reads block through the scheduler until input arrives. An
interactive process may claim the versioned `mg/terminal.h` key-event input
mode while the normal screen is active; only that process may read those
events. During an alternate-screen session, only its owner may claim and read
events. Both transports use the same HID key identity, modifier state, text
codepoint, and repeat state, but not a separate key-release event. An event
reader claimed on the normal screen drains bytes queued before its claim as
byte-tagged events. Alternate-screen clients retain the event-only queue
contract. When a normal-screen owner releases the mode, queued unmodified
text is returned to the cooked byte queue; control and navigation events are
not converted to text. Simple cooked readers such as login retain their byte interface.
Concurrent cooked byte reads return `MG_ERR_BUSY` while a process owns normal
screen key-event input, so they cannot consume bytes from its editing session.

On the normal screen, the terminal consumes Page Up and Page Down from the
authorized key-event reader to move the displayed viewport by one visible
page. Alt+Page Up selects the oldest retained row; Alt+Page Down returns to
live output. Ctrl-modified Page keys and other modifier combinations are
delivered to the application. When an ordinary input event is delivered while
the viewport is historical, the terminal first returns to live output so a
shell cannot edit a prompt hidden from view. Alternate-screen owners receive
all Page events unchanged.

The normal screen and alternate screen each use their existing 512-row cell
ring; scrollback does not add a second history store. Visible rows occupy part
of that capacity, leaving at most `512 - visible_rows` rows before the live
origin. The terminal tracks the live origin independently from the displayed
origin while new output continues to update the ring. It does not follow new
output while scrolled back. If output evicts the viewed oldest row, the
viewport advances only to the oldest row that remains valid. The live cursor
stays at its logical position and is hidden over historical output, then is
restored when the viewport returns live.

`ESC{cls}` is a viewport clear and preserves the logical cursor row and
column. On the live normal screen, it advances the live origin by one visible
page and clears the fresh live rows. The just-vacated rows become the newest
scrollback page; if the 512-row ring is full, only its oldest rows are evicted
to make room. The cursor is remapped to the same row and column in the new
viewport, so later output cannot overwrite retained history. While viewing
history, `cls` blanks only the displayed frame and retains its origin and
cells; navigating, including a boundary Page key, restores the retained page.
On the alternate screen, `cls` clears that screen's visible rows in place,
preserving its existing cursor behavior. Cursor movement commands continue to
address the live logical screen. The `clear` command and Ctrl+L explicitly
clear and home the live cursor after preserving the vacated page.

At a login-session boundary, after sessiond has retired the previous session's
processes, logind invokes a separate kernel operation restricted to its
authenticated session-management service identity. That operation clears
both rings and their history metadata before the next login prompt. The
ordinary clear command cannot erase or expose another session's retained
history.

A full-screen application can acquire the alternate screen, which saves and
restores the normal screen state. Its owner may also request cursor/clear
operations, styled output, batched updates, and a bounded visual overlay.
These operations do not create separate terminals or pseudo-terminals.
Ordinary system output is denied while another process owns the alternate
screen.

The versioned terminal capability query reports whether the current process's
standard output is the interactive console. Applications may use that flag
for in-place carriage-return progress; it is absent when standard output is a
file, including inherited command redirection. This capability does not imply
ANSI or VT support.

Console byte and raw-event queues, their indices and counts, raw-mode owner,
and waiter slots are protected by one IRQ-safe SMP spinlock. Queue overflow
continues to drop new input. Readers register under the lock, release it before
blocking, and recheck the durable queue after wakeup. Input producers use the
scheduler's event-wake handshake: a wake either unblocks a parked waiter or is
recorded if that waiter was preempted or still running before its block call.
No console queue lock is held while a reader sleeps or while debug output is
rendered.

Each USB keyboard source has a separate IRQ-safe lock protecting its report
history and typematic state. The xHCI worker and timer repeat path serialize
those fields through the same lock. Lock ordering is keyboard-source lock to
console-input lock to scheduler lock; terminal ownership transitions take the
terminal lock before the console-input lock. No path takes those locks in the
reverse order. LED transport synchronization occurs after releasing the
keyboard-source lock. A raw client has at most one queued repeat per keycode.
When a newly pressed key takes over repeat generation on a USB source, a
pending repeat for the previous key is discarded. Releasing the active key
also cancels its pending repeats. PS/2 decoder state belongs exclusively to
the BSP's shared i8042 receive handler after initialization; it publishes through the same
IRQ-safe console queues as USB and has no polling producer. Initial keypress
events are preserved, and
already-consumed events cannot be withdrawn.

`PS2_INPUT_DIAGNOSTICS=1` enables a four-row live footer outside the terminal
ring and cursor area; normal builds have no footer, counters or reserved rows.
The existing blink worker refreshes it without needing keyboard input and
without acquiring the console input lock. It reports IRQ1/IRQ12 entry and EOI
counts, keyboard/AUX bytes, decoded makes/repeats, keyboard errors, protocol
bytes, full receive budgets, raw queue puts/drops/coalescing/cancellations,
dequeues/depth and successful key-event returns to the Shoot process. `Shoot`
counts kernel event delivery, not completed shell commands. Snapshots are
approximate atomic observations. Live controller status and PIC masks are
read without consuming data; the observer never reads port 0x60 or issues
commands. Configuration values show the byte read after keyboard quiesce and
the requested receive configuration, alongside initial ACPI routes/flags and
the destination APIC ID. They are not periodic configuration-register reads.
Status, PIC masks, configuration, flags and last-byte values are hexadecimal;
counters, milliseconds, GSI numbers and APIC IDs are decimal.

Process console writes check alternate-screen ownership and render their full
buffer while holding one terminal lock acquisition. A concurrent screen
acquire or release is ordered before or after the complete write, never
between authorization and rendering. Kernel diagnostic writes retain their
kernel-only unchecked terminal entry point.

Shoot uses the loam line editor, standard output, and the process-owned key
event mode for interactive editing. Its event claim is released when each
line read ends, preserving queued ordinary text for the next cooked reader.
Other byte-oriented programs remain on the cooked input path unless they opt
in. Reed uses the alternate screen and the same raw key-event API. The line
editor presents each prompt and input-line redraw as one terminal update, so
moving its cursor to the input anchor is not exposed as an intermediate
framebuffer frame. Application-specific editing, shell completion, and mode
behavior are described in the [Shoot](../shell/README.md) and
[Reed](../editor/README.md) guides.

## Text and control behavior

The output decoder uses Mangrove's strict UTF-8 codec and presents malformed
prefixes as U+FFFD. An incomplete multibyte sequence is retained until later
output supplies more bytes; there is no per-write decoder reset or end-of-input
signal. The embedded regular Unscii 8x16 PSF2 asset has 2,997 Unicode
mappings. It includes printable ASCII, selected accented Latin, combining
marks, box drawing, and block elements. The
renderer uses one cell per code point; a mapped combining mark is drawn as its
own glyph and is not composed over a preceding character. It does not implement
grapheme clusters, East Asian wide cells, shaping, or bidirectional layout.
The bundled font has neither U+FFFD nor CJK U+4E00, so an unmapped CJK scalar
uses the `?` fallback.

The console recognizes carriage return (column zero), backspace (move left by
one cell when possible, without erasing), and line feed (column zero on the
next row). A tab advances with blank cells to the next eight-column stop.
Wrapping is deferred until the next printable character; while that wrap is
pending, the visible cursor is drawn on the last cell of the current row.
Mangrove's byte-oriented console output recognizes its native control stream:
an actual ASCII ESC byte (`0x1b`) followed either by CSI (`[`, parameters,
and a final command letter) or by the legacy `{command}` form during
migration. The CSI protocol borrows no compatibility claim from ANSI, ECMA-48,
VT, or xterm. Both forms pass through one parser, terminal state, renderer,
and process-ownership check. CSI parser state is per process and retains
incomplete sequences across writes; command meaning is independent of write
boundaries. The `mg/terminal.h` output convenience functions emit these bytes
through stdout; they do not invoke a second output-control syscall. Ordinary
braces are printable text;
the source spelling `\e` is not itself a terminal command and is interpreted
only by a program that explicitly translates it to byte `0x1b`.
A C program can emit the same stream with `printf("\x1b{fg:green}...")` or
`console_write()`; Shoot's `say -e` explicitly translates `\e` in an
argument to the ESC byte.

The CSI styling and cursor commands currently recognized are:

The shared logical color indices use the classic 16-color RGB palette in this
order: `0 #000000`, `1 #800000`, `2 #008000`, `3 #808000`, `4 #000080`,
`5 #800080`, `6 #008080`, `7 #C0C0C0`, `8 #808080`, `9 #FF0000`,
`10 #00FF00`, `11 #FFFF00`, `12 #0000FF`, `13 #FF00FF`, `14 #00FFFF`,
`15 #FFFFFF`. The kernel owns this one RGB mapping; kernel and userspace
share the logical index definitions.

| Sequence | Effect |
| --- | --- |
| `ESC[FG;BGc`, `ESC[FGc`, `ESC[;BGc` | Set numeric foreground and/or background palette indices from 0 through 15. An empty field leaves that color unchanged; `-` restores its default. `ESC[-c`, `ESC[;-c`, and `ESC[-;-c` reset foreground, background, or both while retaining attributes. `ESC[c` resets all styling. |
| `ESC[bc`, `ESC[dc`, `ESC[uc`, `ESC[ic`, `ESC[rc` | Enable bold, dim, underline, italic, or reverse-video state. Prefix the attribute with `-` to disable it. Attributes are retained per process but are not visually rendered by the current framebuffer renderer. |
| `ESC[30;12p`, `ESC[30x`, `ESC[12y`, `ESC[p` | Set one-based X/Y position, column, row, or home. Valid out-of-range coordinates clamp to the visible grid; zero, malformed values, and numeric overflow reject the complete command. |
| `ESC[3U`, `ESC[3D`, `ESC[3L`, `ESC[3R`; `ESC[U`, `ESC[D`, `ESC[L`, `ESC[R` | Move up, down, left, or right by the positive parameter, defaulting to one cell. Motion clamps at the visible screen edge and does not wrap. Uppercase finals keep cursor movement distinct from lowercase styling attributes. |
| `ESC[se`, `ESC[we` | Erase the active screen or the complete current line. |
| `ESC[ue`, `ESC[de`, `ESC[le`, `ESC[re` | Erase from the screen start through the cursor, from the cursor through the screen end, or from the cursor through the current line's left or right edge. Directional erases include the cursor cell. |
| `ESC[Ne` | Erase `N` cells starting at the cursor; an omitted count means one. Counts clamp at the visible screen end. Erasing writes blank cells using the current output background and does not move the cursor or shift content. A visible-screen erase preserves scrollback. |
| `ESC[Nti`, `ESC[Ntd` | Insert or delete `N` character cells starting at the cursor. `N` defaults to one and clamps at the current line's right edge. |
| `ESC[Nli`, `ESC[Nld` | Insert or delete `N` lines starting at the cursor. `N` defaults to one and clamps at the bottom of the active screen. Lines shift only within the remaining visible screen area; content shifted past its edge is discarded. |
| `ESC[Nus`, `ESC[Nds` | Scroll the active buffer up or down by `N` rows; the omitted count defaults to one and excessive counts clamp to the region height. Scrolling preserves the cursor and does not add rows to scrollback. |
| `ESC[TOP;BOTTOMs`, `ESC[;s` | Set an inclusive one-based scrolling region or restore the full-screen region. Invalid, reversed, zero, out-of-range, or overflowing bounds reject the command. The region is saved across alternate-screen use; line insertion and deletion are limited to its remaining rows. |
| `ESC[av`, `ESC[mv` | Enter the owned alternate screen or return to the retained main screen. The alternate screen starts with a full-screen scroll region and wrapping enabled; returning restores both main-screen settings. |
| `ESC[wv`, `ESC[-wv` | Enable or disable automatic line wrapping on the active screen. With wrapping disabled, printing at the last column replaces that cell rather than advancing to the next row. The setting is restored with the main screen after alternate-screen use. |
| `ESC[hk`, `ESC[sk` | Hide or show the active screen's cursor. |
| `ESC[bk`, `ESC[uk`, `ESC[vk` | Store block, underline, or vertical-bar cursor shape for the active screen. The framebuffer cursor currently renders the same inverted-cell shape for each value. |
| `ESC[+k`, `ESC[-k` | Save or restore the position in the calling process's output state. Restoring clamps to current dimensions. |

The legacy command set remains accepted while existing output producers are
migrated:

| Sequence | Effect |
| --- | --- |
| `ESC{fg:COLOR}`, `ESC{bg:COLOR}` | Set foreground or background using the same 16 palette names: standard `black`, `red`, `green`, `yellow`, `blue`, `magenta`, `cyan`, `l_gray`; bright `d_gray`, `b_red`, `b_green`, `b_yellow`, `b_blue`, `b_magenta`, `b_cyan`, `white`. These names map in order to the shared logical indices above. |
| `ESC{warn}`, `ESC{err}`, `ESC{ok}`, `ESC{head}` | Apply the existing warning, error, success, and heading semantic styles. |
| `ESC{reset}` | Restore default foreground and background. |
| `ESC{at:ROW,COL}` | Move to one-based visible-screen coordinates. Zero, overflow, and out-of-range coordinates are rejected as a command and displayed literally. |
| `ESC{up:N}`, `ESC{down:N}`, `ESC{left:N}`, `ESC{right:N}` | Move by a positive number of rows or columns. Motion stops at the visible screen edge; it does not wrap. |
| `ESC{hide}`, `ESC{show}` | Hide or show the cursor. |
| `ESC{cls}`, `ESC{cll}`, `ESC{cleol}` | Clear the visible viewport without moving the logical cursor, clear the current line, or clear from the cursor to the line end. On the live normal screen, `cls` retains the vacated page in the ring; on a historical view it blanks only the presentation. |
| `ESC{alt}`, `ESC{main}` | Enter the alternate screen or return to the retained main screen. Repeating `alt` by the current owner preserves the alternate screen; repeating `main` when already on main is a no-op. |

Only the exact forms above are recognized; compatibility aliases and RGB
colors are not accepted. A candidate sequence is bounded to 128 bytes
including its introducer and final. The parser validates a complete command
before applying it and keeps parse/style/saved-position state per process.
Different processes cannot complete each other's partial sequences. Unknown,
malformed, oversized, and process-final incomplete sequences are rendered as
literal text (ESC itself appears as the replacement glyph). A rejected
command has no terminal-state side effect. Output writes are serialized under
the terminal lock; separate process writes may appear between one another's
completed commands.

Commands use the existing terminal control authorization. A process that does
not own an active alternate screen cannot write to it or change it. The ESC
grammar cannot claim keyboard input; applications use the native input API for
that operation. `alt` and `main` use the kernel's existing process-ownership
and raw-input checks. On the ordinary screen, commands can move or clear the
display, so they are not safe for untrusted text:
applications displaying file, network, or log contents must use
`console_write_literal()`/`object_write_literal()`. The styled-write helpers
also send their payload through literal output between canonical style and
reset commands. `type` and `logv` use literal writes. `say` is literal by
default; its explicit `-e`/`--escapes` option
translates selected backslash escapes before writing. When output is
redirected, emitted bytes go to the file unchanged and are not interpreted by
the terminal. Shared command tables treat cell values as literal data, even
when a filename or process name contains an actual ESC byte.

On the live normal screen, `ESC{cls}` retains the vacated visible rows in the
same ring and advances the live origin by one viewport. It preserves the
cursor's row and column by remapping them into the fresh live rows. If the
user is scrolled into history, `cls` blanks the presentation only; the next
scrollback navigation redraws retained cells. Alternate-screen `cls` clears
its visible rows in place. `ESC{at:ROW,COL}` moves without clearing, so a
caller that wants a cleared screen at the origin emits both operations. The
loam `terminal_clear_screen()` helper, used by the `clear` command and Ctrl+L,
emits `ESC{cls}` followed by `ESC{at:1,1}`. Ctrl+L then redraws the Shoot
prompt at the origin. The kernel's authorized session reset remains a
separate operation that erases both rings and their validity metadata.

The terminal ioctl-style operation slots formerly used for alternate-screen,
cursor, clear, and direct styled writes remain reserved in the version-1 ABI
and return unsupported. `terminal_alternate_*`, cursor, clear, and styled
write functions in loam are small encoders for the canonical output stream;
they require interactive stdout for screen controls, and styled writes emit
only literal text when stdout is redirected. The loam line editor therefore
requires console stdout as well as console input; with file stdout its initial
cursor synchronization returns unsupported before reading a key. A launcher
whose own stdout is redirected can explicitly select its writable console
handle through `process_spawn_argv_with_output()`.
Rectangular clearing has no
canonical stream command and is not exposed as a public operation. The
remaining `mg/terminal.h` syscall interface covers distinct facilities that
are not output-control syntax: terminal dimensions/capabilities, input events
and ownership, update transactions, line-editor cursor positioning, and the
completion overlay. These operations do not define a second byte protocol.
There is no PTY or general terminal-device abstraction. The userland line
editor uses native input events rather than escape-sequence key compatibility.

The loam line editor renders its prompt when an input line is prepared (and
again when completion explicitly clears that line). Ordinary insertion and
deletion reposition within the anchored input and repaint only the changed
suffix, clearing any old tail after a shortening edit. After text is written,
the line editor explicitly requests a visible cursor at its final logical
position. The renderer paints it after the transaction's text and scroll
updates. Cursor-only movement changes the input cursor without
rewriting prompt or text cells. History and completion replacements may
repaint the full input text while leaving an unchanged prompt alone. Each
update remains inside one terminal transaction, so temporary cursor positions
are not presented. The terminal renderer still owns cell drawing, wrapping,
and dirty-row presentation; this does not add a userspace screen buffer. Input
offsets retain the existing display model in which each UTF-8 scalar occupies
one cell.

Reed builds its document viewport from the same cell model. Soft wrapping is
Reed's default and is performed at scalar/cell boundaries without changing
logical lines or file bytes. Its optional no-wrap mode applies one shared
horizontal offset to every document line. Reed expands tabs according to its
per-user configuration; this is distinct from the kernel console's fixed
eight-column tab stops described above. Neither renderer performs grapheme
segmentation, wide-character layout, shaping, or bidirectional presentation.

Reed locates the viewport's first logical line, then advances through its
line spans while building visual rows. Visible rows reuse those spans instead
of independently locating each line from the beginning of the buffer. Each
row stops decoding at its right edge, and the status/cursor geometry reuses
the position computed for viewport adjustment. Downward movement tests the
target visual row directly; it does not count every remaining row first.
These are per-update calculations, without a persistent layout cache.
Locating a deep viewport still traverses the preceding text, and a wrapped
row far into a single long line still decodes that line's prefix. The existing
frame comparison emits only changed text/color runs, within one terminal
update transaction. Input events remain ordered and are not discarded or
combined to reduce rendering work.

## Interfaces and implementation

- Kernel renderer and text ring: `kernel/src/terminal.c`, `console.c`,
  `font.c`, and `utf8.c`.
- Kernel input queue and raw event ownership: `kernel/src/console.c` and
  `kernel/src/drivers/input/keyboard.c`.
- Native process API: `libc/include/mg/terminal.h`, implemented by the
  terminal syscall path for dimensions, input, overlays, and update
  transactions in `kernel/src/syscall.c`; its output helpers encode the
  canonical ESC stream through stdout.
- Standard streams and line editor: `libc/src/stdio_stream.c` and
  `libc/src/line_editor.c`.

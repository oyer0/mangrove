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

Each cell background covers the complete row pitch, including the two pixels
of line spacing below its 8x16 glyph. Glyph ink remains confined to the font
metrics, while styled backgrounds meet continuously across adjacent rows.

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
interactive process may claim key-event input on the normal screen. Only the
alternate-screen owner may claim it there. A competing cooked reader receives
`MG_ERR_BUSY` while an event owner is active.

### Native key events

`terminal_read_key_event()` requests key-event version 2. The 24-byte
result keeps the five version-1 words and appends a `source` word. Other
terminal control requests retain their versions. An existing binary that
requests version 1 on the same operation receives the original 20-byte
result and action stream. Version 1 retains the historical left-Control
mask on the prompt Ctrl+C record. The single-key read used by Tmon also
retains the action stream. Applications that track held keys use the
version-2 read consistently for the duration of a claim.

- A physical event carries the canonical HID usage, a source, and that
  source's left/right Ctrl, Shift, Alt, and GUI mask. A USB source is its
  xHCI slot (1–255); 256 identifies translated PS/2. These values identify
  sources in this stream, with USB slots reusable after detach.
- A press has neither the `REPEAT` nor `RELEASE` bit. Repeat and release
  each use their named bit. Press and repeat carry the existing US-keymap
  text hint where applicable. Release has code point zero. A modifier or
  lock press is marked `PASSIVE` and has code point zero. Modifier snapshots
  include the modifier on its press and exclude it on its release. Modifier
  and lock keys do not repeat.
- USB boot reports are snapshots. For changes in one report, ordinary key
  releases use the old modifier mask in prior report order, modifier
  transitions follow in bit order, and ordinary presses use the final mask
  in new report order. The order of simultaneous changes within a snapshot
  is defined by that rule. PS/2 follows translated make/break order; Pause
  has an immediate paired release because its hardware sequence has no break.
- `PASSIVE` also marks terminal-owned actions in the raw stream. Main-screen
  Page Up/Down and their Alt variants act only on press/repeat. Their release
  remains visible without changing scroll position. Alternate-screen readers
  retain Page keys for application use. Ctrl+C uses the event's original
  modifier mask and source at a normal-screen prompt. Without a normal-screen
  event owner, its press requests [foreground interruption](processes-and-syscalls.md#foreground-interruption).
  The press is marked passive if an alternate-screen event owner can observe
  it. A repeat never issues another interrupt.
- Normal-screen readers first receive bytes already present in the cooked
  queue as `COOKED_BYTE` records. These and other software-generated text
  records have source zero and carry no held-key state. Releasing a
  normal-screen claim still transfers queued unmodified actionable text to
  the cooked queue. Physical releases, passive records, and reset records
  do not generate cooked bytes.

### Event loss and lifetime

Start with no tracked holds on each successful input claim. End tracking when
the claim is released or lost. A key already physically held across a claim
can produce a repeat or release without a preceding press. A held-state
client can act on a repeat if appropriate, but only a press establishes a
tracked hold. Process teardown releases its claim. Session reset requires
that the old session and its owners have retired, then discards cooked
type-ahead before the next login. Physical locks and per-source modifier
snapshot semantics survive these ownership changes.

USB slot teardown emits breaks for the source's remembered keys and modifiers
and stops its repeat timer before attempting hardware cleanup. This covers
detach and fatal transfer errors that retire the slot, even if hardware
resources must be retained. An unrecoverable xHCI controller failure retires
all its keyboard sources. Reports from a retired USB instance cannot recreate
its state. Invalid rollover snapshots, a lost report on a still-live USB slot,
and PS/2 decoder errors publish `RESET` with that source. PS/2
provides no reliable detach notification. A silent disconnect looks like a
held key until a decoder reset or the end of the input claim. A reset has
key, code point, and modifier fields zero. Clear tracked holds for the named
source, or for every source when the reset source is zero. When the bounded
raw queue loses a physical transition or source reset, it retains the valid
queued prefix, drops new raw records until that prefix has drained, and
delivers one global reset before accepting more raw input. Coalescing or
dropping a repeat by itself does not lose a held-key transition. Version-1 and
single-key readers skip release, passive, and reset records. These readers have
no held-state contract.

The normal screen and alternate screen each use their existing 512-row cell
ring; scrollback does not add a second history store. Visible rows occupy part
of that capacity, leaving at most `512 - visible_rows` rows before the live
origin. The terminal tracks the live origin independently from the displayed
origin while new output continues to update the ring. It does not follow new
output while scrolled back. If output evicts the viewed oldest row, the
viewport advances only to the oldest row that remains valid. The live cursor
stays at its logical position and is hidden over historical output, then is
restored when the viewport returns live.

The native visible-screen erase blanks cells in the active screen without
shifting them or moving the cursor. It never adds rows to or erases rows from
scrollback. While the normal screen is displaying history, erasing blanks that
presentation while retaining the ring contents; the next history navigation
redraws the retained rows. The `clear` command and Ctrl+L issue a visible-screen
erase followed by cursor home. At a login-session boundary, the separate
restricted session-history reset remains responsible for clearing both rings
and their validity metadata.

At a login-session boundary, after sessiond has retired the previous session's
processes, logind invokes a separate kernel operation restricted to its
authenticated session-management service identity. That operation clears
both rings, their history metadata, and queued cooked input before the next
login prompt. Type-ahead remains available within the current session, for
example when a foreground command finishes and its shell resumes reading.
The ordinary clear command applies only to the display.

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
and waiter slots are protected by one IRQ-safe SMP spinlock. Cooked queue overflow drops new input. The raw queue reports transition loss as described above. Readers register under the lock, release it before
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
keyboard-source lock. A raw client has at most one queued repeat per source and keycode.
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
Mangrove's byte-oriented console recognizes a native control protocol whose
sequences begin with the actual ESC byte (`0x1b`) followed by `[`. Parameters
are separated by semicolons and the final command letter ends the sequence;
there is no closing delimiter. The protocol borrows structural ideas from
ANSI/ECMA-48 but does not claim ANSI, VT, or xterm compatibility. The
`mg/terminal.h` convenience functions encode controls on stdout; they do not
invoke a second output-control syscall. The source spelling `\e` is not a
terminal command; `say -e` translates it to byte `0x1b` before writing.
A C program can emit controls with `printf("\x1b[2c...")` or `console_write()`.

The terminal supports the following commands. Coordinates and color indices
are one-based and zero-based respectively, as shown in each command. All
styling, cursor, editing, scrolling, and screen commands are parsed as a
complete sequence before changing state.

The shared logical color indices map to this classic 16-color RGB palette:

| Index | Color | RGB | Index | Color | RGB |
| ---: | --- | --- | ---: | --- | --- |
| 0 | Black | `#000000` | 8 | Dark gray | `#808080` |
| 1 | Red | `#800000` | 9 | Bright red | `#FF0000` |
| 2 | Green | `#008000` | 10 | Bright green | `#00FF00` |
| 3 | Yellow | `#808000` | 11 | Bright yellow | `#FFFF00` |
| 4 | Blue | `#000080` | 12 | Bright blue | `#0000FF` |
| 5 | Magenta | `#800080` | 13 | Bright magenta | `#FF00FF` |
| 6 | Cyan | `#008080` | 14 | Bright cyan | `#00FFFF` |
| 7 | Light gray | `#C0C0C0` | 15 | White | `#FFFFFF` |

The kernel owns the single RGB mapping; userspace shares its logical indices.
The default foreground is light gray and the default background is black.

| Sequence | Effect |
| --- | --- |
| `ESC[2c`, `ESC[10c` | Set foreground to a palette index, here green or bright green. Indices range from 0 through 15. |
| `ESC[;4c`, `ESC[2;4c` | Set background only, or foreground and background together. Empty color fields leave that field unchanged; `-` restores its default. |
| `ESC[-c`, `ESC[;-c`, `ESC[-;-c` | Reset foreground, background, or both colors while retaining attributes. `ESC[c` resets all character styling. |
| `ESC[bc`, `ESC[dc`, `ESC[uc`, `ESC[ic`, `ESC[rc` | Enable bold, dim, underline, italic, or reverse-video state. Prefix an attribute with `-` to disable it. Combined styling may put colors first, followed by attributes, for example `ESC[2;4;b;uc`. The state is retained per process; these attributes are not visually rendered by the framebuffer terminal. |
| `ESC[3U`, `ESC[3D`, `ESC[3L`, `ESC[3R`; `ESC[U`, `ESC[D`, `ESC[L`, `ESC[R` | Move up, down, left, or right by the positive parameter, defaulting to one cell. Motion clamps at the active screen edge and does not wrap. Uppercase finals distinguish movement from lowercase style attributes. |
| `ESC[30;12p`, `ESC[30x`, `ESC[12y`, `ESC[p` | Set one-based X/Y position, set column, set row, or home. X precedes Y. Valid out-of-range coordinates clamp to the visible grid; zero, malformed values, and numeric overflow reject the complete command. |
| `ESC[hk`, `ESC[sk` | Hide or show the active screen's cursor. |
| `ESC[bk`, `ESC[uk`, `ESC[vk` | Store block, underline, or vertical-bar cursor shape for the active screen. The framebuffer currently renders each as the same inverted-cell cursor. |
| `ESC[+k`, `ESC[-k` | Save or restore the position in the calling process's output state. Restoring clamps to current dimensions. |
| `ESC[se`, `ESC[we` | Erase the active visible screen or complete current line. |
| `ESC[ue`, `ESC[de`, `ESC[le`, `ESC[re` | Erase from screen start through cursor, cursor through screen end, or cursor through the current line's left or right edge. Directional erases include the cursor cell. |
| `ESC[5e` | Erase five cells starting at the cursor. An omitted count means one; excessive counts clamp at the visible screen end. Erasing writes blank cells with the current background and does not move the cursor or shift content. Visible-screen erasure preserves scrollback. |
| `ESC[5ti`, `ESC[5td` | Insert or delete five character cells starting at the cursor. Counts default to one, clamp at the current line's right edge, and preserve the cursor. Shifted content beyond the line is discarded. |
| `ESC[3li`, `ESC[3ld` | Insert or delete three lines starting at the cursor. Counts default to one, clamp at the active editing boundary, and preserve the cursor. Shifted content beyond the boundary is discarded. |
| `ESC[3us`, `ESC[3ds` | Scroll the active buffer up or down three rows; counts default to one and clamp to the region height. Scrolling preserves the cursor and does not add rows to scrollback. |
| `ESC[5;20s`, `ESC[;s` | Set an inclusive one-based scrolling region or reset it to the full screen. Invalid, reversed, zero, out-of-range, or overflowing bounds reject the command. The region is saved across alternate-screen use; line editing is constrained to its remaining area. |
| `ESC[av`, `ESC[mv` | Enter the owned alternate screen or return to the retained main screen. The alternate screen starts with full-screen scrolling and wrapping enabled; returning restores main-screen settings and contents. |
| `ESC[wv`, `ESC[-wv` | Enable or disable automatic wrapping on the active screen. With wrapping disabled, output at the last column replaces that cell rather than advancing. The setting is restored with the main screen after alternate-screen use. |
| BEL (`0x07`, `\a`) | Request terminal attention. The framebuffer renderer has no bell or notification effect. |

The output parser has a 128-byte bound including ESC and the final byte. Its
incremental state belongs to each process, so writes may split a sequence but
one process cannot complete another's sequence. Complete commands are
validated before application. Unknown, malformed, oversized, and process-final
incomplete sequences are rendered literally (ESC itself appears as the
replacement glyph), with no partial terminal-state change. Output writes are
serialized under the terminal lock. The parser's meaning does not depend on
write boundaries.

A process that does not own an active alternate screen cannot write to or
change it. The control protocol cannot claim keyboard input; applications use
the native input API. Screen commands use existing ownership and raw-input
checks. On the ordinary screen, controls can move or erase the display and
must not be applied to untrusted text. Applications displaying file, network,
or log contents use `console_write_literal()`/`object_write_literal()`. Styled
write helpers also send their payload literally between style and reset
commands. `type` and `logv` use literal writes. `say` is literal by default;
its explicit `-e`/`--escapes` option translates selected backslash escapes
before writing. Redirected output receives bytes unchanged and is not
interpreted by the terminal. Shared command tables treat cell values as
literal data even when a filename or process name contains ESC.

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
  native CSI stream through stdout.
- Standard streams and line editor: `libc/src/stdio_stream.c` and
  `libc/src/line_editor.c`.

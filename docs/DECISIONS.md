# Decisions log (draft for the shared ixi JUCE app guide)

Running list of design / behaviour / workflow decisions agreed with the user while building
Slicer (and Lauki). At the end it becomes a guide for future ixi apps, so they all look and
behave the same. Add a line whenever something new is decided.

## Workflow
- Answer in Spanish. Build + test + commit locally after each change; push only when the user
  says so ("sube"). Work on a branch; when the user says "mergea", Claude opens the PR and
  merges it (never without being told). Tags `v*` only when asked.
- Avoid unnecessary GitHub builds: cosmetic / minor changes (texts, labels, tooltips, colours,
  layout, docs) are built and tested in the session (screenshot crop) and go with the next batch
  worth trying or with the merge, not pushed on their own.
- After a UI change, show a screenshot crop. When a CI build to test finishes, give the
  per-platform artifact download links and the run page.
- Changes that affect both apps are passed to the other app's session with exact specs.

## Project / CI
- JUCE 9.0.6 via CMake (FetchContent, `-DJUCE_DIR` override); it was 8.0.12 until v0.2.x. JUCE 9
  needs `libxi-dev` (XInput2) on Linux; no source changes were needed in Slicer. Standalone + VST3 + LV2 (+ AU).
- GPL-3.0-or-later. GitHub Actions only when needed: a pushed work branch builds only the Linux
  Standalone (no plugins, no tests: the full tests run in the session); pushes to main and PRs
  build nothing; tags and manual runs build Linux / macOS (universal) / Windows (a `plan` job builds the matrix). Tests on Linux,
  Release on `v*` tags, docs-only changes skipped. Actions on Node 24 versions.
- Linux binaries are built on `ubuntu-22.04` (glibc 2.35): they run on older distros than a
  24.04 build would. Only the build job; the plan / release jobs stay on 24.04.
- README: short description of the program + screenshot (`docs/screenshot.png`).

## Standalone window
- Linux: JACK (ixi-juce-guide §4). `JUCE_JACK=1`; on the first run (flag `jackChecked`) the Standalone switches
  to JACK if a server answers (pipewire-jack included). Until the user chooses a card in Audio/MIDI Settings, each start takes
  the system's default card and microphone (owner, 2026-12-27; `Source/standalone/SystemSoundCard.h`, from the guide). An install
  of before keeps its card. One client
  with `in_N` / `out_N` ports (one per channel of the device; the extra ones stay idle).
- Maximise button (setTitleBarButtonsRequired via callAsync, or the window opens at its
  minimum size). Restore after un-maximise tracked by the app (KDE did not restore).
- Options menu only has "Audio/MIDI Settings..." (custom standalone app,
  JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP). Save/load/reset state lives in Session.
- The app reopens with the state it was closed with (settings file).

- **Full screen** (shared rule, owner, 2026-12-24; ixi-juce-guide §3): only the field. The last button of the bar
  (hidden when the bar has no room), V or F11 in and out; Esc: each press does the first that applies: cancels a drag, closes Help,
  leaves full screen, clears the selection of boxes (owner, 2026-12-27; `escapePressed`), and held down only the first; it never
  stops the sound; "Exit Full Screen" at the top right while the pointer is within 60 px of the top. Never saved. C does
  nothing meanwhile. In a plugin the field fills the plugin's window.
  - Standalone: `Desktop::setKioskModeComponent` on the window. On Linux that only sets the size, so the window manager is
    asked first for `_NET_WM_STATE_FULLSCREEN` (`Source/X11FullScreen.*`), or a desktop panel could stay on top. The bounds
    kept for the maximise button are not updated meanwhile; closing the app in full screen leaves it first, or JUCE would
    save 0,0 as the window's position.
  - The maximise button gives the keyboard focus back to the editor (the shortcuts did not work until a click).

## Look
- Messages are toasts (bottom right of the main area, 16 px from the edges; dark #1e293b box,
  radius 6, white 12 px bold text; 2.4 s then a 180 ms fade; a new one replaces the old one), no
  status line. Short English sentences ending with a period, names in quotes, "·" as separator:
  `Session "drums" loaded. Missing: kick.wav.` Same component as Lauki (guide templates/ui/Toast.h).
- **Errors are red and stay 5 s** (owner, 2026-12-25, first asked for here; ixi-juce-guide §3): what could not be done or found: "Missing: ...",
  "Could not ...", too long or no memory, no audio input to sample, "Recording failed", "Nothing was recorded.", files that are not
  Slicer sessions. Grey: "Nothing recorded: the signal never reached the Start at level", sampling only the output for lack of an input
  ("Input + Slicer output"), "Load a sample first." A message posted just after an error waits until the error has been there 2.4 s
  (`takeNews` keeps the error apart, or the next message could replace it before it is shown).
- **The look, the cards that fold and Region are the guide's files** (2026-12-25), without changes; `UiKit.h` keeps only the short name `ui`. A closed
  card's title is the shared `FoldHead`: its triangle and text are 2 px to the right of the old ones, and it no longer darkens under the mouse.
- **The background image is read and drawn by the guide's `BackImage.h`** (2026-12-25), whose reduction came from Slicer: it averages the whole area of
  each pixel, so that the thin lines of a score come out even. `FieldImage.h` keeps only what Slicer needs: name, link and id.
- **A click on an empty part of the panel** gives the keyboard to nobody (guide §10): the first menu took it, and with it the arrow keys.
- **Sliders move pixel by pixel** (guide §3): no steps in Box speed (nor in its host parameter), Amount, Gain and Start at. The values shown are rounded.
- **Panel and Full Screen are icons without text** (owner, 2026-12-26; guide §3), 32 px each, the last two of the bar.
  They always stay: in the narrowest windows the L / R peaks go.
- **The wheel over a slider never changes its value** (owner, 2026-12-26; guide §3): it scrolls the panel. `wheelOnlyScrolls` at the end
  of the editor's constructor, and in the colour picker. The wheel over the field is as before.
- **Dragging between the thumbs of Pitch Range moves it whole** (owner, 2026-12-27; guide §3). Slicer keeps its own `PitchRangeComponent` and
  not the guide's `RangeSlider`, because here the range can be upside down (minimum over maximum).
- **Pitch Range has round thumbs** (owner, 2026-12-25), 13 px like every other slider and the other apps; they were rectangles.
- Randomising positions is called **Scramble** (section title); its buttons say only what they
  scramble ("White", "Layers (L)", "All (Layers + Control)"), no "Rnd" / "Random" prefix.
- No bold text in the side panel, nor in the top bar's master box (Vol, its dB value, the L / R peaks; as Lauki).
  The ixi logo (white + orange, no grey frame) is the link to the site
  (`ui::LogoLink`: tooltip "www.ixi-audio.net", pointing hand); no text link, no square before the app name.
- Destructive actions: danger style, click twice ("Sure?", armed style, 3 s) — ConfirmButton.
- Sample menu with the label "Sample" on its left; empty it reads "— Choose or import audio —".
- Samples row (same as Lauki): `Load Sample(s)` (dark, no icon, rest of the width) | `delete` | `delete all` (ConfirmButton,
  danger, a quarter of the width each, 6 px gaps). `delete` removes the sample shown in the menu from the library
  (file kept); in Slicer the next one (or the previous) becomes active and playback goes on, none left = stop.
- Compact right panel (as Lauki v0.3.0): at the default window size (1280 x 780) it fits without scrolling
  (see "Cards that fold"); a tighter spacing is used only when the normal one does not fit (the Sample and Source menus are
  then 20 px high, like every 22 px row, and the cards have 5 px above and below). Background and
  Hide Guides (G) share one row (the colour's hex is the swatch's tooltip); Reverse and Invert Pan share one row
  (no FORWARD / NORMAL badges); the Layers menu sits on the LAYERS & MOVEMENT title row; Scramble in two rows.
- Selection mark (common rule, ixi-juce-guide §3): a frame separate from the box, never its own border:
  1 px blue #2563eb 3 px outside the 10 px box, 1 px white just inside it; the same for one or many; selected
  boxes are drawn on top. Slicer keeps the muted fade on the frame too.
- The White, Black and Grey nodes are 13 px, a little bigger than the 10 px layer boxes (owner, 2026-12-30).
- **Not used in Slicer** (owner, 2026-12-21): the guide's rules for items tied to sounds (ixi-juce-guide §3 / §12,
  from SpinDrum: item context menu, copying a sound with a right-button drag, audio files dropped on an item).
  Slicer's layers have no sound of their own: all of them play slices of the one active sample, and Reverse is
  global. A layer menu would only hold mute and stop, so the **right-click keeps muting the layer at once** (as
  double-click and the keys 1-8); files dropped anywhere on the window go to the sample library.
- Shared look (owner, Dec 2026; ixi-juce-guide §3, GrainBox's design review): last cards SESSIONS and SETTINGS (below);
  **Pitch Range** (was "Vertical Pitch Range"), value `-12 to +12 st`; Play / Stop and Hide Panel icons from
  the shared kit (`playIcon`, `stopIcon`, `panelIcon` in UiKit.h, copied from IxiUiKit.h).
- **Cards that fold** (shared rule from Circles, owner, 2026-12-24; ixi-juce-guide §3): the panel ends with SAMPLING, SESSIONS,
  SETTINGS (before, SETTINGS & SESSIONS was one card). A click anywhere on the title line, meter and badges included, opens or
  closes the card. Closed, SAMPLING keeps its meter and state, SESSIONS a badge with the session's name, SETTINGS one with the
  scale or the grid (none when Off). First time: only SETTINGS open; then plugin state (`openSampling`, `openSessions`,
  `openSettings`), not sessions. A card opened by a click is scrolled into view.
  The compact spacing is chosen as if every card were open, so that opening one does not move the others' rows. With the three
  open, or SAMPLING and SETTINGS (since the Image row), the panel scrolls at 1280 x 780; with either alone it fits, SETTINGS also with an
  image (SlicerTest checks it).
- **Cards that move, and all of them fold** (owner, 29 Dec 2026; ixi-juce-guide §3): the guide's `ui/CardStack.h`, without changes. Every card has its
  function in `InspectorPanel.cpp` (`layOutSamples`...). Their names (`kCardNames`) are in the saved state: never change them. Closed, SAMPLES
  tells the active sample, and LAYERS & MOVEMENT keeps its Layers menu, which works there too. The order (`cardOrder`) and what is open are plugin
  state, not sessions; `reset to default` brings both back, `new session` leaves them.
- **A menu that is switched off while it has the keyboard** left every key dead: choose a Source, press R, and R could not stop it (seen in v0.4.2
  with real keys). `ixi::ui::enableMenu`, for Source and Scale.
- **Background image** (shared rule from Circles, owner, 2026-12-24; ixi-juce-guide §3): SETTINGS, under Background: `Image`
  [Load Image / file name][x]; with an image, `Amount` (35 %) and `Fit` (Stretch / Crop). PNG or JPG, also dropped on the window
  (audio as before). Under everything in the field; never touches the sound. `Source/FieldImage.*`:
  - **Linked, not copied** (owner, 2026-12-24; before, never released, a copy went inside): sessions and plugin state carry
    `image: { path, name, amount, fit }`, found like a sample (the path, else the name next to the session file). Not there: listed in
    "Missing: ...", plain colour, the row shows the name and the link stays when saving again.
  - Sessions and states of the builds that copied it (`data`; in the state, after the XML) still open, and keep their copy when saved.
  - In memory 3840 px at most; EXIF orientation applied (phone photos); more than 120 megapixels refused from the header. Own area
    filter, because JUCE's scaling loses thin lines (a stave). Read on the loader thread; an image that arrives after a reset, a
    session or another choice is dropped; the same file, unchanged, is not read again when switching sessions.
  - The field scales it only when the image, Fit or size change; `reset to default` and `new session` remove it.
- **Region (Start / End)** as Lauki, from the guide's `templates/ui/RegionEditor.h` (`Source/RegionEditor.h`,
  namespace `ui`): title + `Full` button, 120 bars, 12 px handles, no blue top/bottom lines; a click outside the
  band moves the nearest edge, drag the band to move it, double-click anywhere or Full = 0-100 % (toast);
  `In … | Dur: … | Out …`. Values are the `clipStart` / `clipEnd` host parameters (rounded to 0.001), one
  gesture per drag / Full / double-click; at mouse-up the playheads left outside jump into the region.

## Sampling (same card as Lauki's)
- SAMPLING card between Layers & Movement and SESSIONS: title | meter (-60...+6 dBFS, amber mark = Start at) |
  READY / WAITING / ● REC m:ss.s; Source menu (Input 1, Input 2, Input 1+2, Slicer output, Input + Slicer output);
  Start at slider (all the way left = off); button "● Sample (R)" / "■ Stop (R)" (blinks) / "Waiting… (R to cancel)".
  Instead of Lauki's "Into selected pad": a "Make it the active sample" OFF/ON row (default ON): ON = the new
  sample becomes the active one; OFF = only added to the list (active anyway if there was none). Plugin state.
- **Gain** (shared rule from Circles, owner, 2026-12-24; ixi-juce-guide §6): slider under Source, -24..+24 dB, step 0.1,
  double-click = default, one value per source, applied before the meter and Start at; plugin state (`recGain_<source id>`,
  as Lauki). Inputs 0 dB; "Slicer output" and "Input + Slicer output" **+10.0 dB**, the loss measured with one layer at the
  top of the field, pan centre and default master (0.45 = -6.9, master -3.1): sampled four times in a row it keeps the level
  (SlicerTest). With the 8 default layers the loss changes with the sound and the pass (4 to 10 dB measured), so no fixed value
  is exact and the level can rise: the user lowers the Gain.
- The Gain and Start at rows are **1 px** apart (shared rule, ixi-juce-guide §3 "Side panel measures"): the only two slider rows
  next to each other in the panel.
- Shortcut **R** in every app (Lauki had it first; ixi-juce-guide §3). Scramble Layers moved from R to **L**
  (L = Layers, next to N = Nodes). Rec WAV in the top bar stays as it is.
- Files: `~/Music/Slicer/recordings/rec-NNN.wav`, 32-bit float, max 1 minute; loaded like an imported file, so
  sessions and the plugin state find them by path. Source and Start at are plugin state, not session data.
- Audio input: optional stereo bus, enabled in the Standalone; disabled by default in VST3 / LV2 (the host may
  enable it); none in the AU. The input is never mixed into the output, so the Standalone keeps it unmuted.
  Also when the host bypasses Slicer: `processBlockBypassed` outputs silence (JUCE's default would pass the
  input through).
- Rec WAV (top bar): **24-bit stereo** WAV, like Lauki (ixi-juce-guide §3); a mono output goes to both
  channels. The audio thread only try-locks the writer (SpinLock, as Lauki). Stopping with no frames written
  (e.g. the engine was suspended) deletes the empty file and says "Nothing was recorded."
- Rec WAV saves **straight to `~/Music/Slicer/slicer_YYYY_MM_DD_HH_MM_SS.wav`, no dialog** (owner, 2026-12-22:
  Slicer was the only ixi app that asked where to save when stopping). Same as Lauki, SpinDrum, GrainBox,
  StockSynth and SHELL: toasts "Recording to <file>", "Recording saved to <full path>" (texts as theirs, not
  Slicer's quoted-name style), "Recording failed: <why>"; a second file in the same second gets "(2)".

## Sessions
- **The common session code** (owner, 2026-12-24; ixi-juce-guide §5 "One session code"): the guide's `SessionStore.h` and `SessionRow.h`,
  unchanged. The state keeps the same format, so the lists of earlier versions open (SlicerTest, with a state written by v0.4.1). In Slicer
  `new session` also removes the samples: its tooltip says so (`setNewSessionTooltip`).
- JSON with `"app"`, settings, `samples` [{path, name}] and `activeSample`. Sessions of
  another app are refused. Suggested name `<app>-<sample>-<date>.json`.
- Samples: absolute path, else looked for by name next to the session file; missing ones are
  reported. Same files already loaded → no reload.
- The list and the selected session are saved in the plugin/app state.
- Layout: row 1 `Session [combo][×][Save][Import]`; row 2 `[new session]`; `reset to default` is the last row of SETTINGS
  (sizes in the Slicer InspectorPanel). Combo texts "No sessions" / "None selected".
- Picking the current session again reloads it. × removes it from the list (file kept, no
  confirmation), enabled whenever a session is selected. Import: multi-select, only the
  chosen files. new session = no samples + defaults; reset = defaults, keeps samples.
- Switching sessions never starts or stops playback (new samples load while the old one
  plays, then the library is swapped).

- **Layer colours** (owner, 2026-12-30): each box of a session has its `color` (`#rrggbb`), so a session comes back with the same colours, also in
  the plugin state. Without it (presets, older sessions) they are random, as when the number of layers changes, `new session` and
  `reset to default`. The first web app ignores the key; `web/index.html` reads and writes it.

## Pitfalls already hit
- `if (auto* a = juce::JSON::parse (...).getArray())` dangles: keep the var in a local.
- A plain ComboBox does not fire when the selected item is picked again.
- Hosts call get/setState and the destructor from their own thread (LV2 on Linux: always).
  Applying a session there races the editor (heap corruption). Lock the message thread, but with
  a time limit: JUCE-based hosts block their message thread during getState, so a plain
  MessageManagerLock deadlocks. Fallback: cached state / apply later on the message thread.
- Under Xvfb, JUCE desktop windows need a window manager (openbox), or X fails with BadAtom.
- A host test must never send a block larger than prepareToPlay announced (it corrupts the
  VST3 wrapper's buffers, which looks like a plugin bug).

## Animation
- Moving boxes, playheads and meters are redrawn at a fixed 15 fps (dragging at 60). No
  control in the UI and not stored in sessions.
- **Idle = no repaints** (owner, 2026-12-23): stopped, not recording and with Box speed 0, the editor paints
  nothing; SlicerTest checks it ("Idle"). Anything that must animate while idle has to be agreed and noted here.

## Playback
- A playhead never stays outside its slice: when the slice moves away from it, it jumps into the
  slice after 40 ms (5 ms fade out / 5 ms fade in). Region does it at once on mouse-up.
- Output channels = the output bus (1 or 2), not the buffer's channel count: the buffer has
  max(in, out) channels, so a mono output with a stereo input gets the mono downmix on channel 0.
- Samples are decoded whole into memory (float): files longer than **30 minutes** are refused with a
  message (a long file takes gigabytes, and a damaged FLAC / Ogg header can claim hours); an allocation
  failure is reported instead of crashing. Loading stops between files / 1M-frame chunks when the
  processor is destroyed.

## Limiter (owner, 2026-12-26; ixi-juce-guide §6)
- `Source/source/Limiter.h`, from the guide: after Vol and before the meters, SAMPLING's output source and Rec WAV. Only over 0 dBFS; 3 ms
  of delay, on or off, told to the host.
- Parameter `limiter` (the last one, on by default), saved in the sessions and in the plugin's state. A session without it opens with it on,
  the presets too. Row `Limiter` in SETTINGS; an amber badge says how much it takes off, the most of the last second.
- The tests of the presets' level turn it off, or they would always pass.

## Recordings, host state and NaN (guide §6, §10; 2026-12-27)
- When the sample rate changes, SAMPLING and Rec WAV end and it is told in red; the files keep what was played at their rate, and the sample is
  loaded as usual.
- Sampling goes from Waiting to Recording with `compare_exchange_strong`: stopped in that very block, it stays stopped.
- Space, R, V and F11 held down count once (`isRepeat`).
- Host state: `snippets/TimedMessageLock.h`. A state that is being applied stays as the pending one until the cache has it, so a host that asks
  meanwhile never gets the one from before.
- A parameter that a host sets to NaN counts as its default (`finiteOr`, `getParam`). NaN and infinite samples of a broken file are silence.

## Code review (2026-12-19)
- Checked with ASan + UBSan and TSan builds of SlicerTest (see CLAUDE.md, Build & test).
- A drag cancelled by opening Help ends the node's host gestures (touch automation stopped writing).
- `StyledButton::setStyle / setFontPx / setRadius` repaint only on a real change; the Play button's
  icon is set only when the play state changes (it was repainting ~35 buttons a second while idle).

## Versions and releases
- Tags `vX.Y.Z` (0.x.y until the app is finished), CMake project version = tag, release title
  "<App> vX.Y.Z", zips `<App>-vX.Y.Z-<Platform>.zip`. The app shows "v<version>" next to its name
  (it used to say "v.25th"). The user creates the tag (from the web or the terminal); the release
  job creates the release or, if it exists, uploads the zips.

## Pitch grid
- "Grid" selector (replaces "Snap to Grid"): Off / Cents / Scale / Harmonic, plus a Scale selector
  with SonicPen's scales (same ids, names and steps; its "Free" is Grid Off). Only the Grey node
  snaps; the boxes (layer volume) never do.
- **Detune** (Grey node, horizontal; owner, 2026-12-27): at most a tone (2 st) **from the first layer to the last**, shared out among the layers
  (`slicer::kMaxSpread`). Before, and in the web app, up to 6 st from each layer to the next: 42 st with 8 layers. The readout shows the whole of it,
  with two decimals. Sessions keep the x of the node in the old units (12 st per layer across the field): those of before with a tone or less
  sound the same, wider ones open with a tone. **Automation of `Grey X` recorded in a DAW gives a smaller detune**: say it in the Release notes.
  With the Scale and Harmonic grids a detune smaller than the distance to the next note is not heard.
- Scale: the root is the sample's own pitch (0 st). Every layer's pitch (base + i x spread) is
  quantised to the nearest scale note, so all layers always play in the scale.
- Harmonic: as SonicPen's "Harmonic series of the lowest note": harmonics h1, h2, h3... of the
  bottom of the pitch range; every layer is quantised to the nearest one.
- Cents: the old snap, Grey node only. Sessions: `pitchGrid` / `scale` (ids); `snapGrid` still
  written (true = Cents) and read from web / older sessions.
- The grid lines are drawn on the field with the guides (root / octaves stronger).
- **Seven more scales** (guide §3, owner, 2026-12-25): Phrygian, Spanish, Harmonic minor, Pelog, Iwato, Bhairav, Diminished, after the old ones. The
  code is the guide's `PitchGrid.h`, copied. Pelog has its real tuning (0, 120, 270, 670, 785 cents): its lines, the Grey node and the layers fall
  between semitones. Sessions and states keep the scale by its id or number, so they open the same; **`Scale` automation recorded in a DAW
  may change scale** (the host keeps it as 0..1): say it in the Release notes.
- With Scale, a spread takes the layers past the Pitch Range, as always here; the guide keeps quantised pitches inside it. Not changed, because the
  sessions already made would sound different.
- **Pitch numbers** (shared rule from SpinDrum, owner, 2026-12-22; ixi-juce-guide §3): at least 3 numbered
  references are always in view, whatever the Pitch Range. The step is the widest of 12, 6, 3, 1 or 0.5 st that
  leaves 3 numbers where they fit (16 px from the edges), else 0.1 st: ±12 shows -6, 0st, +6; -2..+5 every
  semitone; -1..+1 every 0.5 st. Slicer's axis is two linear halves around 0 st (top = Pitch Range top, bottom =
  bottom), so the numbers are counted in pixels with that mapping, not on a linear range
  (`slicer::pitchLabelStepCents`, `forEachPitchLabel`). They keep Slicer's place and style: on the right edge, next
  to the semitone ticks, in every grid mode; `+4.5` for a number between semitones (with its own 7 px tick);
  never closer than 12 px. Ranges with both ends of the same sign squeeze the range into one half: there the rule
  can fail (e.g. +35..+36 has no room for any number), as the ticks already did.

## A sound inside the app (guide §4; owner, 2026-12-27)
- `Resources/snake.flac`, chosen by the owner, who confirmed that it may be distributed: 12.83 s, stereo, 719 KB, as it came. A new processor has it in the library, stopped, so the
  first Play sounds. Deleted, or after "new session", it does not come back; a state or a project without it does not get it.
- In the sessions its path is `builtin:snake` and its name `snake`. The web app ignores it; an older Slicer says that it is missing.
- In the tests `SlicerAudioProcessor::startWithSound` is false, except in "Sound inside".

## Presets (Dec 2026)
The four of the guide (§5 "Presets"), in `presets/`. They bring no samples: they play the user's, so they are made to work with any sound and length.
- *Calm*: three long loops of different lengths, so that they never line up, a fourth below the sample's pitch and slightly out of tune (0.15 st in all), so
  that they beat slowly; the boxes drift slowly. *Rhythm*: five slices of 1, 2, 3, 4 and 5 sixteenths of the region at the same pitch, so the loops keep in
  time. *Melody*: nearly the same slice on three neighbouring notes of the minor scale (2, 3 and 5 st); the boxes go up and down and the notes take turns.
  *Extreme*: eight short grains an octave below, spread over a tone, backwards, no grid, the boxes at full speed with WARP.
- Made again on 2026-12-27 for the smaller detune (see "Pitch grid"): before they used up to 6 st per layer.
- A session without `samples` and without `image` leaves the image as it is. The presets have no `clip` either: the **region** belongs to the user's sample.
- With the loudest sample that can be (a chord of saws at 0 dBFS), 40 s of each peak from -9.5 to -2.8 dBFS (in SlicerTest). They bring their master Vol, like
  any session: -3 dB, Extreme -8 dB.

## Web version (2026-12-30)
- A small demo in one file, `web/index.html` (ixi-juce-guide §13), asked by the owner. What it leaves out, the browser limits and the reasons: `docs/WEB.md`.

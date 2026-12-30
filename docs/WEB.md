# The web version: how it is made and why

For any Claude session that touches `web/index.html`, or that makes a page like it for another ixi app. Written 30 Dec 2026, from Slicer v0.4.2 (4a392e9); brought up to v0.5.0 the same day, asked by the owner (layer colours in the sessions, bigger nodes, the limiter).

**What is whose.** *Owner* = the owner said it. *Session* = the session that wrote it chose it; change it with a reason. Nothing else here has been approved one by one.

## What it is for

- *Owner*: let people see what the app does before installing it, and reach those who will never install it. They use it less technically.
- *Owner*: it need not do 100 % of the app. The hard or unimportant parts stay out (background image, cards that move or fold). The engine need not be exact, only good enough that nobody notices. The graphics need not be as polished.
- *Session*: it is a **demo of one release, not an eighth app to keep in line**. A change in the app does not oblige a change here. The owner has not said so in these words: ask before giving it more weight.

## The file

One self-contained file with no build step and no dependencies, as the guide asks (ixi-juce-guide §13). It opens from `file://`. Its parts, in order:

| Part | What |
|---|---|
| `<style>`, HTML | The guide's palette and measures, simplified |
| `<script id="model">` | The maths of `SlicerModel.h` and `PitchGrid.h`. Runs in the page **and** is put before the worklet's code, so both use the same |
| `<script id="worklet">` | The audio thread: `processBlock` + `renderVoices` of `PluginProcessor.cpp`, and `Limiter.h` |
| `<script id="presets">` | `presets/*.json`, copied |
| main `<script>` | State, audio start, samples, Rec WAV, sessions, field, panel, keys |
| `<script id="snake">` | `Resources/snake.flac` in base64: **one line of 980 000 characters, the last of the file** |

Do not print the whole file. Read it with `cut -c1-300 web/index.html`, or `grep` with `| cut -c1-300`. If a preset or the sound changes in the app, copy it here: `engine-test.js` fails when they differ.

## Decisions

### Engine
- **JavaScript, not WebAssembly** (*session*). Slicer's engine is mixed with JUCE in `PluginProcessor.cpp`, so it would have to be separated first, and it is only some 270 lines. In JavaScript, 8 layers take under 1 % of a core (Node, this container). For an app with a JUCE-free `dsp/` folder, WebAssembly is the better way: SpinDrum's engine gave the same samples, bit by bit, in a test.
- **Ported line by line**, with the app's constants: smoothing 20 / 30 / 30 ms, stop fade 30 ms, 40 ms outside the slice and then a jump of 5 + 5 ms, Web Audio's pan law, linear interpolation.
- **Differences**: blocks are always 128 samples; slices and rates are worked out only when a parameter changes; the pan coefficients glide from the last block's instead of working both ends out; with the limiter on, a last clamp at 0 dB.
- **Grey node, left / right**: as the app, 2 semitones at the most from the first layer to the last. The owner found that it seems to do nothing. It works (400 Hz becomes 449 Hz in layer 7), but it hardly shows, and Scale or Harmonic hide it. A wider range was offered, not decided. If it changes, remember that the app opens such a session cut to its own 2 semitones.

### Between the page and the audio thread
- **Parameters**: the page owns them and sends the whole object at each change (`changed()`).
- **Boxes**: the audio thread owns them, so they move with the tab hidden too. About 60 times a second it sends back positions, playheads and meters. Before the first Play the page moves them.
- **Dragging a box**: each message with boxes has a number, and the page keeps the last one of each box. A position that comes from before that number is ignored; without this the box jumps back for a moment.
- **No `SharedArrayBuffer`**: it needs special server headers, which GitHub Pages cannot set. Any static https host will do.

### Browser traps
- Sound starts only after a click or a tap: hence the Play of the welcome card.
- The worklet is loaded from a `data:` URL: Chrome refuses a `blob:` one on `file://`.
- Sounds are decoded with an `OfflineAudioContext` at 48 kHz, so they load before the first Play. The samples are then handed to the audio thread, not copied; the page keeps only the 900 peaks. Limit: 10 minutes (the app: 30), for the memory of tablets.
- `navigator.audioSession.type = 'playback'`: meant to sound on an iPhone or iPad with the silent switch on. **Not tried on a real one.**
- Double click is detected by hand in the field, because the same code serves mouse and touch.

### Sessions
- **The same `.json` as the app** (version 2), Grey node's x included (`greyXToSession`), and the `color` of each layer.
- A page cannot open files by their path. The session names its samples and the page looks for those names among the loaded ones; the rest are listed in red. The library is never replaced.
- *Save* keeps it in `localStorage` **and** downloads the file: a browser may delete what a page keeps (Safari, after 7 days without use).
- The last state comes back on reload; the user's own sounds do not.

### Interface
- **Touch**: hit areas of 24 px instead of 12, bigger buttons, and several fingers at once (`drags`, one per pointer). On a phone the panel goes under the field, and the volume and the readouts are hidden.
- The guide's rules that were kept: Esc never stops the sound, "Sure?" on what destroys, errors in red for 5 s, the keys, the selection frame, at least 3 pitch numbers in view.
- Added because they were cheap: Rec WAV (24-bit), full screen, background colour, Help.
- `R` does nothing: there is no sampling.

- **The limiter is always on, without a switch** (*owner*, for every web version): a session with it off plays with it on here. Its badge shows, to the left of `reset to default`, only while it turns the output down.

- **Welcome card** (*owner*, for every web version; ixi-juce-guide §13): over the field at every load. Its Play or Space start the sound and close it; Esc only closes it (*session*).
  While it is open the top bar's Play is hidden, with its room kept.

### Left out
Plugin and automation, MIDI, SAMPLING, background image, cards that move or fold, sound card choice, sample paths.

## Tests

```bash
node web/test/engine-test.js
NODE_PATH=$(npm root -g) node web/test/page-test.js
```

The first runs the engine alone: loop points, pitch, scale, pan, reverse, stop and jumps without clicks, limiter, 200 random states. The second runs the page in Chromium with mouse and keys, and on a simulated iPad and iPhone. Look at its screenshots too: the tests did not see that the phone's top bar was cut.

## Not checked

- Safari, Firefox, a real iPad, iPhone or Android.
- By ear against the app, or sample by sample against the C++ engine.
- Opening in the app a session saved here (only read in the code: it should open, and find the sounds that are next to the `.json`).
- It is not published anywhere. `snake` may be distributed inside the app (owner); before publishing the page, ask whether that covers a public page too, where anyone can take the sound out.

## Doing the same for another app

1. Read the pure maths, the audio callback, the field's paint and mouse code, the session functions and the presets. The rest of the app is not needed.
2. Copy this file's skeleton: audio start, messages, sessions, toasts, `sure`, `dragger`, `opts`, the frame loop, the tests.
3. Write the engine and test it in Node before the interface.
4. Agree first with the owner on what stays out.

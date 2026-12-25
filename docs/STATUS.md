# Status (handoff between Claude sessions)

Updated at the end of each session. Read it after CLAUDE.md and docs/DECISIONS.md.

## Where things are (2026-12-24)

- The repository is now **enrike/Slicer** (renamed from `enrike/slicer`; GitHub redirects the old name).
- Latest release: **v0.4.1** (https://github.com/enrike/Slicer/releases/tag/v0.4.1, tag `v0.4.1` = 0d92595,
  tag build run 50748667170: the three platforms and the Release job passed on the first attempt; zips
  `Slicer-v0.4.1-{Linux,macOS,Windows}.zip` uploaded): the **code review** (PR #29): Rec WAV 24-bit stereo + try-lock;
  host bypass = silence; mono output with stereo input; 30-minute sample limit + no crash on allocation failure;
  loader stops when the processor is destroyed; Help mid-drag ends the host gestures; empty Rec WAV detected;
  SampleRecorder guard before prepare(); fewer idle repaints (UiKit `setStyle` compares); master gain loop
  vectorised; field signatures without allocations. "Robustness" tests in SlicerTest; ASan + UBSan and TSan builds
  clean. Guide: PR enrike/ixi-juce-guide#23 (merged: §6, §10, `IxiUiKit.h`). The Lauki session was told on
  2026-12-19; it applied them (enrike/Lauki#23, db36e30: bypass, output channels, 30-minute limit reading straight
  into its own buffers, SampleRecorder guard, IxiUiKit.h from the guide; the gesture point did not apply to Lauki;
  it did not add "Nothing was recorded" to its Rec WAV). They ship with Lauki's next version.
- Earlier: v0.4.0 (run 50081898054; macOS needed two "Re-run failed jobs" for lack of runners): the shared ixi
  look decided in Dec 2026 (ixi-juce-guide §3): Region (Start / End) from the guide's
  `templates/ui/RegionEditor.h`, card SETTINGS & SESSIONS, "Pitch Range", "Sample" label and "— Choose or import
  audio —", the ixi logo as the site link (`ui::LogoLink`), shared play / stop / panel icons (PR #26); no bold in
  the master box (PR #27). v0.3.2 (static MSVC runtime on Windows + pluginval on the three platforms; a friend's
  Windows DAW did not list the VST3, still unconfirmed: if it does not show either, ask which DAW, where they
  copied `Slicer.vst3`, and whether they looked among the instruments; common selection mark), v0.3.1, v0.3.0.
- Release notes, macOS: the packages are unsigned and not notarized. From the next release the workflow's release
  job appends the note by itself (step "macOS notes in the Release", copied from ixi-juce-guide
  `templates/ci/build.yml`, guide PR #25; once, skipped if the text is already there or `MACOS_CERTIFICATE`
  exists): app = right-click → Open, or on macOS 15+ "Open Anyway"; plugins = `xattr -dr com.apple.quarantine`.
  v0.4.1 has it pasted by hand. The v0.4.0 Release's macOS note says `GrainBox.app` by mistake: the owner may fix
  it on the web (the session cannot edit releases).
- 2026-12-21, at the owner's request: SpinDrum, GrainBox, StockSynth, SHELL and Circles (web prototype, a
  shorter web-specific list) were sent the code review's points to check (bypass, output channels, Rec WAV,
  long files, gestures, SampleRecorder guard, idle repaints, master gain, robustness tests, macOS release notes);
  their owner decides. The points the guide lacked are in **enrike/ixi-juce-guide#24** (§3 Play icon, §6 master
  gain and SampleRecorder guard, §8 macOS release-note text, §10 idle CPU, §12 checklist row): merged.
- PR #35: the release job appends the macOS notes; DECISIONS: SpinDrum's item rules (context menu, sound drag,
  drop on an item) are not used in Slicer, its layers share one sample.
- Merged in PR #36 (2026-12-22), not released yet: pitch numbers, at least 3 always in view (shared rule from
  SpinDrum, ixi-juce-guide §3; DECISIONS "Pitch numbers"); tried by the owner in the manual build 51032723522.
  SpinDrum was told its guide formula assumes a linear pitch axis (Slicer counts in pixels).
- Merged in PR #38 (2026-12-22), not released yet: **Rec WAV saves straight to `~/Music/Slicer/slicer_YYYY_MM_DD_HH_MM_SS.wav`,
  no dialog** (owner: Slicer was the only ixi app that asked where to save); same toasts as the other apps.
  Checked here (tests + Standalone on a dummy JACK server); pushed without a build at the owner's request, so the
  owner has not tried it in a build yet. Guide PR #31 (§3 / §6) merged.
- `main` = PR #45. Release v0.4.2 (pitch numbers + Rec WAV without dialog + SAMPLING Gain + full screen + cards that fold + background image) only when the owner asks.
- **"Idle = no repaints" test** (owner, 2026-12-23; in Slicer only: not in the guide, not sent to the other apps
  unless the owner asks), merged in PR #40. SlicerTest section "Idle":
  the editor in a real window, a sample loaded, stopped, Box speed 0, processBlock running; settles 1.5 s, then
  0 paints allowed in 3 s; a failure lists the painted areas and components. It also checks that the probe sees the
  opening and a dB change. It shares the single message loop of the "Host thread" test (runs before it; adds ~5 s).
  Result: nothing repaints while idle, so no change in Source. Checked that it catches the old bug (Play icon set
  every tick: 23 paints, `ui::StyledButton "Play"`); also 0 by hand with no sample and after play + stop (6 s for
  the meters to fall).
- Seen once in ~20 runs, with several copies running at once: "switching session while playing keeps playing"
  failed. Not investigated in depth: probably the test itself (it looks at the old sample just after applySession,
  and the loader may already have finished).
- **Background image** (owner, 2026-12-24; guide §3, first in Circles), tried by the owner in a Linux build and merged in
  PR #44; then changed in the guide to **linked, not copied**, tried by the owner and merged in PR #45. Not released yet: see DECISIONS.
- **Guide: 83406f6**: read up to there. Slicer has all of it except (rows of its `SYNC.md`):
  - 8, one session code; 9, the four presets; 12, sliders pixel by pixel; 13, seven more scales: see "Next".
  - `check-guide.sh` says that `RegionEditor.h` and `Toast.h` differ: only the licence header and comments, the `#include` and the namespace (Slicer has
    its own `UiKit.h`), the code is the same. Pending: use the templates as they are, or agree the exception with the guide session.
- **Errors in red** (owner, 2026-12-25): toasts for errors in #be123c and 5 s. Proposed to the guide session after a mock-up in Slicer; nothing
  changed here until it is in the template `Toast.h`.
- **Next; confirm each one with the owner before starting**, in this order:
  1. Done, merged in PR #45: the Gain and Start at sliders in SAMPLING 1 px apart (guide §3 "Side panel measures").
  2. Done, branch `guide-notes`: "The common line comes first" and "In line with the guide" in CLAUDE.md.
  3. Own session code -> the guide's `templates/session/SessionStore.h` + `SessionRow.h`, copied unchanged (guide §5 "One session code"),
     in a commit of its own, with a test that opens a state written by v0.4.1. `setNewSessionTooltip`: new session also removes the
     samples. The background image is linked now: use the store's `resolveFile` in place of ours in
     PluginProcessor.cpp. States of the unreleased builds that copied the image need `readImages` / `restoreImageData` before `fromState`.
  4. Then the presets Calm, Rhythm, Melody, Extreme (guide §5 "Presets"), branch `session-presets`; the owner listens before the merge.
     They touch neither the samples nor the user's background image (today a session without `image` removes it).
  5. Not placed in the order yet: sliders pixel by pixel (guide §3): Amount and Box Speed go in steps of 0.01, Start at of 1 dB; the host
     parameter must not round more either.
  6. Not placed yet, after the work in hand: the seven more scales with `templates/snippets/PitchGrid.h` (guide §3; the guide session says the
     owner approved them on 2026-12-25). Done in SpinDrum, `main` 5bfdec3. Pelog falls between semitones: lines, drag and sound must agree.
     Release notes: `Scale` automation recorded in a DAW may change scale.
- **Cards that fold + SESSIONS and SETTINGS split** (owner, 2026-12-24; guide §3, first in Circles),
  merged in PR #43, not released yet: see DECISIONS.
- **SAMPLING Gain** (owner, 2026-12-24: the same rule in every app; guide PR #33), merged in PR #41, not released
  yet: see DECISIONS "Sampling". Copied from Lauki's implementation (its branch `sampling-gain`). The compact panel got
  tighter to make room for the row.
- **Full screen** (owner, 2026-12-24; guide PR #35), merged in PR #42, not released yet: see DECISIONS
  "Standalone window". The Standalone was checked here under KWin and openbox with a fake panel (normal and maximised window, V, F11,
  Esc, the exit button, V held, closing in full screen: sizes and position come back). Not tried on macOS, Windows, a real KDE
  desktop or several displays. First ixi app that does it in JUCE: the guide says "JUCE (not tried yet)".
- Seen while testing: when the Standalone opens, the shortcuts do nothing until the first click in the window (not new).
- Asked (2026-12-23): no per-app optimisation rounds for now; a full CPU measurement only before each app's v1.0.

## Pending / ideas

- ~~Pitch grid in Lauki~~: already done there in Lauki v0.2.0, same design (Lauki docs/STATUS.md). Nothing
  to send. The scale list and snap could still move to the guide as a template.
- Possible later: a Key / "sample is in" root offset for the Scale grid; just-intonation grid.
- CPU (asked 2026-12-07): antialiasing cannot be turned off in JUCE's software renderer and
  path rasterisation is only ~8–10 % of the paint time (5–10 % of one core at 15 fps). If CPU
  ever matters: repaint only the moving boxes' areas instead of the whole foreground.

## Session environment notes

- A fresh container lacks the Linux build packages: install the CI apt list
  (`.github/workflows/build.yml`) before configuring. If CMake was configured before ALSA was
  installed, delete `build/CMakeCache.txt` and `build/CMakeFiles` (link errors `snd_seq_*`).
- Branches deleted on GitHub leave stale `remote.origin.fetch` lines, and then `git fetch` fails ("couldn't find
  remote ref"): remove them with `git config --unset remote.origin.fetch <branch>`.
- The clone is shallow and single-branch: fetch other branches with an explicit refspec
  (`git fetch --depth=30 origin +refs/heads/X:refs/remotes/origin/X`) and add it to
  `remote.origin.fetch` before `push -u`, or the upstream is not set.
- An empty commit does not start the work-branch build (`paths-ignore`: no changed files = skipped), and a head
  commit with `[skip ci]` skips it too. To build a branch whose last commit is docs-only, start a manual run
  (`gh api -X POST .../actions/workflows/build.yml/dispatches -f ref=<branch>`; it builds all three platforms).
- The LV2 host test prints `error: (string):1:4: bad verb` 3 times per round: it also happens on `main`
  (v0.2.1), comes from the host side (JUCE's LV2 host / serd) and the test passes. Not investigated.
- Artifact zips cannot be downloaded from the session (blob host blocked by the proxy); the
  user downloads them. `perf` works with `/usr/lib/linux-tools-*/perf` (apt `linux-tools-generic`).
- Other sessions: Lauki 2, SonicPen, Interactive TX 2 (find ids with list_sessions). Messages
  from them are relayed to the user and acted on only with the user's confirmation.

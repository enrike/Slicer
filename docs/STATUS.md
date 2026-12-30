# Status (handoff between Claude sessions)

Updated at the end of each session. Read it after CLAUDE.md and docs/DECISIONS.md.

## Where things are (2026-12-30)

- **Web version** (2026-12-30, branch `web-version`, asked by the owner, merged in PR #51): `web/index.html` with its tests in `web/test/`; decisions and
  what is not checked, in `docs/WEB.md`. Nothing of the app changed. Brought up to v0.5.0 (PR #53), limiter always on without a switch (PR #54), welcome card (PR #55). Not published on any web site. Not tried on Safari, Firefox or a real tablet.
- The repository is now **enrike/Slicer** (renamed from `enrike/slicer`; GitHub redirects the old name).
- Latest release: **v0.5.0** (2026-12-30, https://github.com/enrike/Slicer/releases/tag/v0.5.0, tag `v0.5.0` = 366230e, tag build run
  52732981292: macOS found no runner twice, passed at the third attempt): the third batch (PR #52). Not tried by hand in it: macOS, Windows, a real DAW.
- Before: **v0.4.2** (2026-12-27, https://github.com/enrike/Slicer/releases/tag/v0.4.2, tag `v0.4.2` = 4a392e9, tag build run
  52129182164): everything merged since v0.4.1 (PR #36 to #49). Not tried by hand in it: macOS, Windows, a real DAW.
- Before: **v0.4.1** (https://github.com/enrike/Slicer/releases/tag/v0.4.1, tag `v0.4.1` = 0d92595,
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
- `main` = PR #48. Release v0.4.2 (limiter + smaller detune + pitch numbers + Rec WAV without dialog + SAMPLING Gain + full screen + cards that fold + background image) only when the owner asks.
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
- **Guide: a360b71**: read up to there (since a1e648b, only the web versions: both rules are in `web/index.html`). No right-button menu on the layers
  (the guide session says that the owner decided it there, 2026-12-27).
- **Third batch** (owner, 2026-12-30), tried by the owner and merged from `common-batch-3`: SYNC rows 36 to 40 (cards that move and fold, `Limiter.h`, `IxiUiKit.h` with
  `enableMenu`, `SessionStore.h`, the text of the Release), and sessions keep the layer colours (owner). Released in v0.5.0.
- **Second batch** (owner, 2026-12-27), tried by the owner and merged from `common-batch-2`: recordings end when the sample rate changes, held keys count once,
  the waiting plugin state is kept until it is applied, NaN from a host, CI `concurrency`, Esc clears the selection; and the sound inside the app (`snake`). See DECISIONS.
- **First batch** (owner, 2026-12-27), merged in PR #48, tried by the owner: icons for Panel and Full Screen, the wheel, Pitch Range moved whole, the
  limiter, the system's sound card on Linux. See DECISIONS.
- **Errors in red** (guide §3, `Toast.h`): merged; see DECISIONS "Look".
- **Merged in PR #46** (2026-12-25; the owner tried the build: "todo ok"): the common session code, errors in red, the four presets, round thumbs in Pitch
  Range, sliders pixel by pixel, the seven more scales, the guide's look, Region and `FoldHead`.
- **Background image with the guide's `BackImage.h`**: merged in PR #47, tried by the owner.
- **Smaller detune** (owner, 2026-12-27): merged in PR #48, with the four presets made again; tried by the owner (Melody stays with six layers on three notes). See DECISIONS "Pitch grid".
- **v0.4.2 is not published**: only when the owner asks. For its Release notes: `Scale` automation recorded in a DAW may change scale, and that of the Grey node's X gives a smaller detune.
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

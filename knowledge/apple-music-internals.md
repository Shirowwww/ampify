# Apple Music for Windows: what is known

Findings from package `AppleInc.AppleMusicWin_1.1540.23042.0_x64__nzyj5cx40ttqa` (Windows 11 build 26200), then checked
again on `1.1792.39682.0`, the version of the Windows bench. What is marked "verified" was observed. The rest is inferred.
The Atmos measurements in [atmos-loudness.md](atmos-loudness.md) were taken on `1.1540.23042.0`.

## Package and processes

- The MSIX package is installed in `C:\Program Files\WindowsApps\AppleInc.AppleMusicWin_<version>_x64__nzyj5cx40ttqa\`.
  The folder is read-only and protected, so a proxy DLL cannot be placed there. Launch command:
  `explorer shell:AppsFolder\AppleInc.AppleMusicWin_nzyj5cx40ttqa!App`.- Two processes (verified):
  - `AppleMusic.exe`: the interface. **WinUI 3 / embedded Windows App SDK** (`Microsoft.UI.Xaml.dll` from the package),
    views and models in C++/WinRT: `AMP.UI.Views.dll`, `AMP.UI.Controls.dll`, `AMP.UI.ViewModels.dll`,
    `AMP.Services.dll`. It also contains V8 / `JavaScriptCoreV8.dll`, `JetEngine32.dll` (Apple's "Jet" engine, used for
    store pages) and WebView2.
  - `AMPLibraryAgent.exe`: library, playback, downloads, DRM. It loads Apple's ported frameworks: `CoreFoundation`,
    `Foundation`, `AVFoundationCF`, `CoreMedia`, `CoreAudioToolbox`, `CoreFP` (FairPlay), `CoreADI64`, `libdispatch`,
    `objc`.
- The interface talks to the engine through out-of-process COM (verified in `AppxManifest.xml`, see
  [manifest-com.txt](manifest-com.txt)): `com:ExeServer AMPLibraryAgent.exe`, class `AMP.Core.IAMPMusicLibrary`
  {68E7097C-F969-4006-AAC3-95115F0ED1C4}, proxy/stub `AMPLibraryAgent.Proxies.dll`. Interfaces: `IAMPLibrary`,
  `IAMPMusicLibrary`, delegates `PlaybackEventDelegate`, `LibraryEventDelegate`, and others. Commands mostly go through
  `MediaAppExecAgentCommandAsync` / `MediaAppExecFetchRequestAsync` (log: `kExecAgentCommand`). The engine starts at the
  first playback, or when that COM class is activated.
- **Full component metadata.** The package contains `AMP.Core.winmd` (engine) and `AMP.Services.winmd` (1,035 types:
  playback, queue, equalizer, lyrics, Atmos and lossless badges, settings...). The content of `AMP.Services` (types,
  methods, fields) is in `winmd/AMP.Services.txt`, and that of the player views in `winmd/AMP.UI.Views.txt`. It is the
  map of the app: an interface or a mod can call these services instead of guessing.
- Protocols handled: `music:`, `musics:`, `itms:`, `itmss:`... A link
  `music://music.apple.com/...` opens the page in the app but does not start playback.
- A module scan of a running `AppleMusic.exe` showed about 250 modules, including `Microsoft.Web.WebView2.Core.dll`,
  `JavaScriptCoreV8.dll`, `Microsoft.UI.Xaml.dll`, `Microsoft.UI.Xaml.Controls.dll`, `Microsoft.UI.Xaml.Internal.dll` and
  `WinUIEdit.dll`. `AMPLibraryAgent.exe` loaded about 200 modules.
- Apple Music 1.1540 is aligned with Windows App SDK 1.8.

## Playback (engine `AMPLibraryAgent.exe`)

- Player: the C API `AVCFPlayer*` exported by `AVFoundationCF.dll` (list: [exports/AVFoundationCF.txt](exports/AVFoundationCF.txt)).
  Apple Music creates a new player for each playback context.
- App volume: `AVCFPlayerSetVolume(player, float)` (linear 0..1, the slider at 18% is about 0.178). The app reads the
  volume back with `AVCFPlayerGetVolume`.
- Atmos volume (Sound Check, the CoreMedia loudness mode, measurements, what works): see
  [atmos-loudness.md](atmos-loudness.md).
- Sound Check: the app calls `AVCFPlayerItemSetLoudnessInfo` ("adjust to album loudness") when items are created. **No
  level is applied to Atmos items**: measured 5 dB lower than the same song in stereo (stereo -31.6 LUFS, Atmos
  -36.6 LUFS at the output, over 0 to 90 s of one song).
- Effects: an audio tap (`play> effects> create tap`, `AVCFAudioMixInputParametersSetAudioTapProcessor`) feeds the built-in
  equalizer (`EqualizerViewModel` in AMP.Services).
- Reliable Atmos detection (verified): the CoreFoundation description of the item's track format. Atmos is
  `mediaSubType:'qec3'` (encrypted E-AC-3) with a `'qc+3'` layer of 16 channels. Stereo is `'qaac'` (AAC) or `'qlac'`
  (ALAC). `AVCFPlayerItemIsRenderingSpatialAudio` stays at 0 and is useless. A stable id per variant:
  `AVCFPlayerItemCopyCurrentStableVariantID` (a hash, stable from one session to the next).
- Audio output (verified by a Windhawk mod that hooks WASAPI in `AMPLibraryAgent.exe`):
  - **stereo:** `IAudioClient` / `IAudioRenderClient` in shared mode, float32, 2 channels, 96 kHz on the test output. Apple
    recreates the stream at each format change. The player volume is already applied in the samples: -15.95 LUFS is
    measured before volume for a song leveled by Sound Check, which is about Sound Check's target;
  - **Atmos:** **no** `IAudioRenderClient` stream. The sound goes through Windows' spatial audio API
    (`ISpatialAudioClient` -> `ISpatialAudioObjectRenderStream`, mono objects rendered by Dolby Atmos for Headphones). To
    act on Atmos sound, hook `ActivateSpatialAudioStream`, `Begin/EndUpdatingAudioObjects` and
    `ISpatialAudioObject::GetBuffer`;
  - the test output was a stereo USB headset at 96 kHz float, with Dolby Atmos for Headphones.
- **The interface shows the player volume.** A change through `AVCFPlayerSetVolume` moves Apple Music's slider (observed:
  55% in stereo, 71.67% in Atmos with +5 dB). The Atmos leveler reads that volume and applies its own gain to the samples.
- **Where the position of the song is (1.1792, measured 2026-11-05).** `INowPlayingItem.CurrentPosition` moves
  about once a second while the song is heard, and the SMTC timeline too (about a second behind it). Both stay at 0
  while the song loads (the first second) and for as long as its stream does not come, though Apple's state says
  playing: a first look at the position was made on a PC where every stream stalled (see "Songs stuck at 0:00"
  below) and concluded wrongly that the position never moves. So a clock must not count time Apple has not shown:
  `PositionClock` (`src/core/player_model.cpp`) counts on from the last value that changed, for two seconds at
  most, and does not step back for a value read late (see "What the lyrics fill keeps to" below). The lyrics view also tells the position: `KaraokeLyricsView` → `get_ViewModel` → `CurrentLine` →
  `StartTime`, the line Apple lights up (used when Apple's value is 0; slots in `src/core/amp_abi.hpp`). Apple's
  views are bound with `x:Bind`: `DataContext` is empty all the way up, and the models come from each view's own
  `get_ViewModel`. Identifiers and slots: read the `GuidAttribute` and the method order of the interface from the
  package's `.winmd` with `System.Reflection.Metadata` (`winmdidl` fails without its references).
- **Songs stuck at 0:00 (2026-11-05).** Apple's streams (`streamingaudio`, `aod`, `mvod.itunes.apple.com`) resolve
  first to an IPv6 address of Apple's own CDN (`2a0f:3400:…`, `*.aaplimg.com`) that some home connections cannot
  reach, and Apple Music never falls back to the IPv4 address that answers: every song stays at 0:00 while its
  lyrics and cover load. The songs are fetched by Windows' HTTP stack (`webio.dll` under WinHTTP, `WININET.dll`),
  whose Winsock imports are **delay-loaded**: an import hook that only walks the regular import table never sees
  them. Ampify puts the IPv4 addresses first in every resolver answer (`apple.network`, `src/win/network_fix.cpp`),
  regular and delay-loaded imports of every module, also those loaded later.

- **Lyrics without the pane (1.1792, slot read from the winmd).** Apple loads a song's lyrics only when its lyrics
  pane opens: until then `ILyricsInfo.HaveLyrics` is false. Its pane calls `IPlayer.GetNowPlayingLyricsAsync(LyricsSource)`
  (slot 49, an `IAsyncAction`). `LyricsSource` is Any = 0, None = 0, UserCustom = 1, Store = 2, StoreSyllable = 3:
  read the values from the winmd's constants (`tools/dump-winmd.ps1` writes them), never from the order of the names.
  Ampify called slot 49 at each new item and every 3 s after until 09/11/2026, from its own thread, while Apple's
  panes make the same call on the interface thread: the likely cause of a full-screen lyrics pane left empty until the
  next song, and of a freeze at a song change with the side pane open. It is now left to Apple's panes; Ampify asks
  only `GetLyricsAsync(descriptor, StoreSyllable)` (slot 50, three times at most, `src/win/amp_player.cpp`).
- **A wrong lyrics source spoils Apple's own pane (1.1792.39942, issue #5, 2026-11-16).** Until 16/11/2026 Ampify
  passed 4 for StoreSyllable, a value past the enum. Apple answered with the `timing="Line"` TTML (8 kB for "The Fate
  of Ophelia") and kept it for the song: its pane, opened later, showed whole lines instead of words, until a song
  changed with the pane open (the pane then asked first). With 3 the answer is the `timing="Word"` TTML (39 kB, with
  background vocals and translations), Apple's pane stays word by word, and Ampify has the word times at the song's
  start, before any pane opens. The earlier findings "Apple Music on Windows has no word timing" (05/11 and 12/11)
  came from this wrong value. Check a change here against Apple's pane with Ampify off (`ampify restore`) and on.
- **How Apple draws the fill (1.1792.39942, issue #5, traced live 2026-11-18).** Under each `Border#WordByWordHost`
  of the line being sung, every row of words becomes: a container at opacity 0 holding the word sprites (masks of
  Win2D drawing surfaces over a colour brush), and a `SpriteVisual` over the row whose brush is a
  `CompositionMaskBrush`: mask a `CompositionSurfaceBrush` of a `CompositionVisualSurface` (its `SourceVisual` is
  that hidden container), source a `CompositionLinearGradientBrush`, relative, (0,0) to (1,0), four stops: sung colour
  at 0 and at the edge, unsung colour at the edge and at 1. Apple writes the edge's static offset at each word's start
  (the word's left edge, within 100 ms of the song's position) and moves it between with an animation of its own,
  which a read never shows. Paused, Apple spreads that edge over the word instead (middle stops apart, the two colours
  still in pairs; seen 2026-11-24 behind Ampify's gradient). When the line ends Apple draws it plainly again (the masked sprite goes). Background
  vocals (`BackgroundWordByWordHost`) keep the masked structure all along, whatever line is sung. Lines are not
  virtualized: a song's 90 hosts stand in the view at once. Opening the full-screen player or the mini player left a
  single `KaraokeLyricsView` to follow, its height changing: Apple seems to move the same view between them. Ampify's `apple.lyricsFill` gives each row's mask a gradient of its own,
  moved by a key-frame animation along the TTML word times (`src/win/lyrics_fill.cpp`, `src/core/lyrics_fill.cpp`).
  With `soft`, the two middle stops have a path each, a soft width apart (0.6 of the row's height, so the romaji get a
  narrower one), each clamped to 0..1 in its expression: the sung stop is held between the previous word's end and
  the sung word's end, the unsung stop between the sung word's start and the next word's start. One gradient over the
  row then draws what the iPhone app draws with a gradient per word: until 2026-11-26 the soft part was centred on a
  single edge that went half a width past each word, so the next word's first letters lit 26 to 75 % before it
  started (issue #5, "Pisces and a Gemini"); now 1 to 4 %, the iPhone app's 1 to 6 %. Right-to-left lyrics (Arabic,
  seen 2026-11-26 on Elyanna's "Ganeni"): Apple lays the words of such a row from the right and runs its gradient
  the other way; its romaji row under it stays left to right. Ampify reads where the words stand along each row's
  own gradient (`SpansAlong`): until then, the crisp edge of an Arabic row lit it whole and went out backwards. A row
  whose words do not follow one another along its gradient is left to Apple.
- **How Apple lifts the sung words (1.1792, read in `AMP.UI.Views.dll` and traced live 2026-11-26, issue #5).** Each
  word visual of a sung row (in the hidden container the row's mask draws) rests centred in the row (row 43.04 high,
  word 28.64, Offset.Y 7.2 in the side pane) and rises 2 up: a `Vector3KeyFrameAnimation` on `Offset` from
  `this.StartingValue`, over the word's remaining time clamped to 400 to 3000 ms; a word already sung is set up at once.
  Apple starts it again at each step of its once-a-second clock, so a word rises late, in 0.2 to 0.3 s, and sometimes
  in two goes (a static Offset read mid-way, 5.219, shows the restart). The iPhone app (measured on a 60 fps
  recording) lifts a word from its start over about a second, slowing down: 10 % at +40 ms, 90 % at ~680 ms. With
  `soft`, Ampify gives each word's `TransformMatrix` an expression that takes Apple's motion back out, read from the
  Offset the compositor draws (`this.Target.Offset.Y`), and adds its own lift, a key-frame path per word on the row's
  timeline (`LiftPath`, sampled from `LiftAt`). The rest
  height comes from the row and word heights: after a pause or a jump back Apple leaves a line's words up.
- **What the lyrics fill keeps to (1.1792, measured 2026-11-19, issue #5 again).** Apple's own karaoke clock (the view
  model's `CurrentTime`, slot 7, a TimeSpan) also moves only once a second (every ~1020 ms). Ampify reads Apple's
  position every 250 ms, so each new value arrives 0 to 250 ms late, and the delay slides slowly as the two rhythms
  drift, then falls back: taken as is, the clock stepped back by ~230 ms at each fall, every 30 s on one PC and every
  few seconds on a user's, and the fill jumped back with it while Apple's words (which rise as they are sung) ran
  ahead of it. `PositionClock` now keeps counting when a new value is behind the count by less than a late read
  (400 ms): measured against Apple's `CurrentTime`, the clock stays within -54 to +15 ms instead of -243 to 0. Each
  line's view (`AMP.UI.Views.KaraokeLyricsLine`, `IKaraokeLyricsLine` `{BB160C7B-E826-523B-A5F9-1A44A4C0861B}`,
  `get_Start` slot 22, a TimeSpan) gives the start Apple bound it to, the same ms as the TTML: the fill matches rows to
  lines by it, so two lines of the same size in a row stay apart. Closing the lyrics pane drops its view; reopening it
  builds a new one with new lines, so the fill looks for views every second while none shows (a walk is ~4 ms) and
  for lines at once when a view shows again; before, it took up to 15 s, Apple's own fill showing meanwhile.
- **How Apple fills a word (1.1792.39942, issue #5, read 2026-11-16, not yet traced live).** Each word of a line is an
  `IKaraokeLyricsWord` (`{291C0608-078A-5CA2-BF99-7BA6EB1548EB}`): `Begin` and `End` in ms (Int32, slots 14 and 16),
  `WordId` (slot 18) and `Position`, a float with a setter (slots 8 and 9), most likely the fill the view draws. The
  line (`IKaraokeLyricsLine`) gives `Words` (slot 19) and `ActiveWordId` (slot 28), the model `CurrentTime` (slot 7).
  A user's 60 fps recording shows the fill moving in steps (still for 2 to 4 frames, then 3 to 7 px further) and a
  word left half lit until the next one starts, which then lights the rest at once. A smoother fill would set
  `Position` of the active word from a steady clock at each frame and keep Apple's own writes from fighting it: first
  confirm on screen that `Position` is what the view draws, and how often Apple writes it.
- **Which words Apple grows and lights up (1.1792.39942, issue #16, disassembled 2026-12-05).** The word model in
  `AMP.Services.dll` decides as the word starts, in the routine that moves the lines' `Position` along the song: a
  word is `IsEmphasisEligible` when it lasts 1000 ms or more and its text has 7 UTF-16 units or fewer. It then raises
  the change, and the line view (`AMP.UI.Views.dll`) reads `get_IsEmphasisEligible` (slot 10) right away, in the
  same call, to start the animations of its letters (`letterVisual.Scale`, `letterVisual.Offset`, a glow). A word that
  follows one without a leading space is grown with it, as one. Clearing the mark from outside, even every second,
  comes too late; `apple.lyricsEmphasis` hooks that getter's vtable entry instead and answers false for the words of
  the lines it leaves without the effect (`src/win/lyrics_emphasis.cpp`). Every character of a Chinese or Japanese
  line is a word, so any held for a second got the effect.
- **The full-screen lyrics scroll before the line lights (1.1792, traced 2026-11-12).** At each new line Apple calls
  `ChangeView` without animation (`ViewChanging`, then `ViewChanged` not intermediate within 16 ms; the glide seen
  is Apple's own animation), then puts the line in its `Current` state 0 to 31 ms later. Code that follows both
  events must not act on the scroll alone: the sung line is then still the one ending. `apple.lyricsBefore` centred
  that ending line at the scroll's end, a whole line down, and came back as the new line lit
  (`src/win/lyrics_window.cpp`, `ScrollFollowsSungLine`).
- **Where the full-screen lyrics put the sung line (1.1792, traced 2026-11-18).** Apple's scroll always ends with the
  sung line at the very top of its lines (`VerticalOffset` = the line's layout top in the scrolled content); what puts
  it lower is the top margin of that content (the `StackPanel` in `ScrollContentPresenter`): 412 in a viewport 1080
  high, the same for every song of a view, 60 in the side panel. Three quick "next" in a row once left it at 0: the
  sung line then stood at the top for every song after, until the full-screen player was opened again, and nothing
  of the lines before it showed. `apple.lyricsBefore` keeps that margin at half the viewport or more
  (`LyricsTopRoom`), and follows any margin Apple writes since.
- **A large cover.** The play bar's `Image#StaticArtwork` is a thumbnail. Apple's own loader is a static of
  `AMP.UI.Views.UIBroker` (`IUIBrokerStatics` AC46998B-…, slot 34 `GetImageSource(Artwork, Double scale, Double width,
  Double height) -> ImageSource`), given the item's `IArtwork`. Library covers sit on disk in
  `Apple Music Library.musiclibrary\artwork\<GUID>_sk1.jpeg`, mostly 600 px wide, some 800 or 1200.
- **Artist page and credits.** No WinRT call takes an artist or song id and returns a biography or credits: Apple's
  pages come from its JavaScript "Jet" stack (`JetEngine32.dll`), deserialized into models such as `ArtistBioHeader`
  and `ArtistBioInfo`. Reaching them means navigating Apple's own stack (`IServiceProvider.get_NavigationService`,
  `ArtistDetailPageDestination` built by an action, no public constructor). Not done; songwriters are in the TTML.
- **Running one of Apple's actions (1.1792, checked with a real click on 2026-11-05).** A view model's `...Action`
  properties (`INowPlayingViewModel.GoToNowPlayingItemAction`, `ScrubForwardAction`...) return an object with no
  runtime class name, not an `ICommand`: `Execute` is out of reach. Apple runs them with the static
  `IUIBrokerStatics.GlobalDispatchActionAsync(Object) -> IAsyncAction` (slot 25), as its own menus do. The display's
  go-to action opens what the song plays from: its album, or the playlist of a library file, at that song
  (`src/win/lcd_links.cpp`). Posted mouse messages (`PostMessage WM_LBUTTONDOWN`) never reach WinUI's `Tapped`: a
  test of a click needs real input (`SendInput`, with the window in front).

## Pitfalls observed

- The package folder is read-only. Apple Music's writes to AppData and HKCU are redirected into
  `%LOCALAPPDATA%\Packages\AppleInc.AppleMusicWin_nzyj5cx40ttqa\LocalCache\` (MSIX virtualization).
- Logs: ETW in `...\LocalState\Logs\*.etl`, readable with `tracerpt <file> -o x.csv -of CSV`. The active file is empty until
  it has run (one rotation per launch).
- Preferences: `...\LocalCache\Roaming\Apple Computer\Preferences\AMPLibraryAgent.exe.plist` (binary plist; `volumeWSG`,
  `losslessEnabled`, `downloadDolbyAtmos`, `crossfadeSeconds`...).
- Injection: Apple Music accepts a DLL injected at process start (Windhawk works too), and a hot reload. Nothing points
  to anti-debugging detection.
- After a restart, the play queue is empty: playback can only resume by a click from the user. The Windows media commands
  (SMTC) handle play, pause, next and previous, but not choosing a song or a position.
- A freeze of about 7 s around 15 s into the first Atmos song after a launch happens with no mod at all (a FairPlay key
  request times out at 20 s, then the retry succeeds). It is not a bug to blame on mods.
- First launch: an MPEG LA licence (buttons Agree, Decline, Save As) opens before the main window, then, after sign-in, a
  "Welcome to Apple Music" screen (Start Listening). While they are open there is no XAML window.
- Cover and lyrics of the playing item (read from the 1.1792 metadata, `src/core/amp_abi.hpp`): `INowPlayingItem.get_Artwork`
  (slot 11) gives an `Artwork`, queried as `IArtwork`: `get_Uri` is a `Windows.Foundation.Uri` whose absolute address is
  probably an `mzstatic.com` template with `{w}`, `{h}`, `{c}` and `{f}`; `get_BGColor` is a `Windows.UI.Color` (A, R, G, B).
  `get_LyricsInfo` (slot 46) gives `ILyricsInfo`: `HaveLyrics`, `GetTTML` (timed lines and words), `GetStaticLyrics`,
  `GetLanguage`. Lyrics may come some seconds after the track starts.
- Versions: `1.1540.23042.0` and `1.1792.39682.0` are both in the tested list (`facts/apple.json`). 1.1792 changed the
  interface identifiers of `IPlayer` and `INowPlayingItem` but not their slots, so the player is read by trying each
  identifier in turn (`src/core/amp_abi.hpp`); the Windows media session (SMTC) is the fallback when none answers.
- Windows media session (SMTC), seen in 1.1792: the artist field holds "Artist — Album" and the album field is empty, so
  the player model splits it. The length often arrives a poll after the track change. The thumbnail is the cover as a
  JPEG of about 40 to 170 KB; its content type reads "image/jpeg,image/jpe,image/jpg", keep the first entry.
- Closing the main window (or `taskkill` without `/F`) only hides Apple Music in the notification area: the process
  keeps the kernel loaded and blocks a rebuild. Stop it with `Stop-Process -Force` before linking.
- Changing an extension setting with `ampify config` does not restart the extension: `ampify extension disable <id>`
  then `enable <id>` does.
- Minimizing the window closes the lyrics pane: restored, the window shows its page without it (1.1792.39942, seen on
  2026-11-30 with Ampify off as well as on). Not Ampify's.

## Top bar: search and back in the title strip (`apple.topbar`, 2026-11-06)

- Apple Music's history goes back only. The 1.1792 metadata (`knowledge/winmd/AMP.Services.txt`) has `GoBack` and
  `CanGoBack` on `ISidebarViewModel`, `IBackNavigationHost` (with `ClearBackStack`, `AddToBackStack`) and the web view
  host, and `PushNavigationStack` / `PopNavigationStack` on `INavigationService`; no `GoForward`, `CanGoForward` or
  forward stack anywhere. A forward arrow would need a history of Ampify's own that does not see Apple's own
  navigations, so the strip has none.
- No Apple method is called, and no vtable slot was needed. The field is Apple's own: the NavigationView's
  `ContentControl#PaneAutoSuggestBoxPresenter` moves from `Grid#AutoSuggestArea` into a cell of Ampify's strip (a Popup
  of the window), so the `AutoSuggestBox` inside keeps its handlers (text, suggestions, submit); the cell takes the data
  context the presenter inherited. The NavigationView binds `Content` on the same presenter object, wherever it is.
  Its `ClosedCompact` state (sidebar folded and closed) collapses that presenter and shows `PaneAutoSuggestButton`;
  Apple's own template (`AMP.UI.Controls.pri`) also shows `TogglePaneButton`, the hamburger, and sets
  `PaneHeaderGrid.Height` there, so `NotClosedCompact` is not an empty state: holding the NavigationView in it hid the
  folded sidebar's hamburger. While the field is in the strip Ampify takes only the presenter's `Visibility` setter out
  of `ClosedCompact` (after leaving the state, so WinUI undoes the collapse) and puts it back on release, entering the
  state again from `NotClosedCompact`. The setter cannot be found by its target alone: `TargetPropertyPath.Target`
  looks the element's name up from the path object, outside the template's namescope, and throws E_FAIL (0x80004005);
  the first version stopped there and fell back, which left a 55-pixel band above the folded column's hamburger. Each
  setter is read on its own, and without a resolved target the presenter's is the only `Visibility` setter of the
  state that collapses (the others show `PaneAutoSuggestButton` and `TogglePaneButton`). The four setters' values come
  boxed as `IReference<Int32>` (1, 0, a Double for the height, 0), never as `IReference<Visibility>`: read as the
  enum, none collapsed, the fallback held `NotClosedCompact`, and the folded column started without its hamburger
  until the first hover open and close (seen 2026-11-07). Holding `NotClosedCompact` stays as a fallback if the setter cannot be found or the collection refuses the change. The arrow is Ampify's button; a click invokes Apple's
  `Button#NavigationViewBackButton` through its automation peer (as a click on it would), and Apple's arrow stays in
  place with opacity 0.
- Apple's sidebar header makes room for its own arrow in code (`AMP.UI.Views.dll`, read from the 1.1792 binary): while
  the back button is enabled, `Grid#PaneHeaderGrid` gets a left margin of 5 (6 in the Compact display mode) instead
  of -26, and `TextBlock#AppName` 26 instead of 34; the title and `MenuButton#MoreButton` are collapsed by its
  `PaneClosing` handler and shown by its `PaneOpening` handler, and its `DisplayModeChanged` handler shows them unless
  the mode is Compact. With the arrow in the strip, that room made the logo jump some 30 pixels right after the first
  navigation (open and pinned pane), and the folded column hid its logo for an invisible arrow. While the strip holds
  the arrow, both left margins are held at the values Apple wrote last without it (until it is seen without its arrow,
  as when the strip turns on with a page to go back to, the 1.1792 values -26 and 34), and given back on release while
  the arrow shows.
- The field and the arrow centre on the caption buttons, whose height is the AppWindow title bar's (`TitleBar.Height`,
  device pixels; 32 at 100%), not on the 40-pixel strip: centred on the strip they sat 5 to 6 pixels low at 125%.
  They keep at least 4 above: at the top of a 32 caption line they touched the window's top edge. They stay 32 high,
  Apple's search box's own height (its TextBox's `MinHeight`): a 28 slot cut off the box's bottom line and corners.
- Apple's own layout and a theme's top bar put `Grid#TransportBar` in the strip: the strip shows only when the bar
  starts lower than 40 pixels. The window's passthrough regions (`InputNonClientPointerSource`) are Apple's plus
  Ampify's, merged every quarter second, since Apple sets its own again as its layout changes.
- Apple's caption region is the window's top 64 pixels whatever the layout, its bar at the bottom included (1.1795,
  read 2026-12-20 from Ampify's "Window regions" log line). Its passthrough regions are the bounds of its own controls
  as they are drawn, a theme's margins included: the sidebar's back arrow, "···" and search field, the bar's buttons,
  artwork and toggles. Ampify's buttons in the sidebar's header (the Marketplace's entry, the pin) are not among them:
  in Apple's own layout the entry stood at 8 to 36, and its top fell to the caption, until Ampify gave the part of its
  buttons above the pane's region (which starts at 32) a region of its own (`ButtonsInStrip`). `WM_NCHITTEST` sent to
  the window or to its `InputNonClientPointerSource` child answers the caption (2) over every passthrough region too:
  it tells nothing of them.

## Reliability: freezes, stuck library, error 9039 (research and code audit, 2026-11-05)

Source: an online survey (about thirty pages: Apple Community, Microsoft Q&A, GitHub AMWin-RP, press). Dates are those of
the pages. Not verified on a real Apple Music. Ranked by how often users report it and whether Ampify can act on it:

1. **Slow interface, freezes, "Loading Library" that never ends** (very frequent, last seen May-June 2026). Probable
   causes: WinUI 3 with many elements, web views for some pages, network waits. Ampify can only add its own load
   (below). Not mitigated.
2. **Playback stuck at 0:00 or without sound** (AMPLibraryAgent waits on the network or the audio device). The
   IPv6 part is already fixed (`apple.network`). The rest is inside Apple's agent, out of the kernel's reach.
3. **High CPU and memory** (the agent, the audio engine, WinUI with many elements). Not mitigated.
4. **Freeze with the lyrics or the queue open** (AMWin-RP #193, reported 2025, still open in May 2026). A maintainer
   suspects UI Automation tree searches block the app. This is the one case where Ampify's own code can be the cause:
   see "UI-thread audit" below.
5. **Slow start, first song blocked**: already described above (the 15 s block, Apple's bug). Still reported on
   Apple's forums in 2025 ("songs stop after 15 seconds", often the first song after the PC starts, more with
   Lossless); the workarounds given there are restarting the song or jumping past 15 s, which is what the playback
   guard does. No fix from Apple found (2026-11-09).
6. **Lyrics** (black background, sync, word timing): Apple announced word-by-word lyrics for Windows in its
   1792 build (October 2026, press report, not checked on screen).
7. **Scroll at about 30 frames a second** on WinUI 3 scroll bars (microsoft-ui-xaml #5850). A framework limit.
8. **Error 9039 / error -50, library does not open**: no official fix. The cases found involve sign-in, permissions,
   AirPlay, or a large external library. Diagnostic only; Ampify never deletes the library.
9. **Output does not follow the default device change**: reports from 2024. Apple has not confirmed a fix, so this stays
   open until it is seen on screen.
10. **Dolby Atmos not offered** (Dolby Access): Apple and Dolby's problem, out of Ampify's scope (Atmos is never touched).
11. **iPhone sync and playlist folders**: Apple Devices, out of scope.

### Freeze watch (`apple.watchdog`, on by default)

- The kernel queues a heartbeat to the interface thread about every 200 ms (`PostToUiThread`, one at a time) and a
  monitor thread looks every 100 ms. Each beat is stamped when queued: the wait until it runs is the block, without
  the beat period. A wait of 300 ms or more is a stall. It is logged when the beat runs, as
  `UI thread stalled N ms, while: <what Ampify was doing>`, and a line for each minute in which a beat waited 100 ms
  or more gives the beats, the worst delay and the number of stalls (every minute until 2026-11-30: 60 lines an hour
  that said nothing).
- What Ampify was doing comes from `ActivityScope` markers (`src/core/ui_watchdog.hpp`): "theme tick" (the posted
  tick), "theme pass after a change" (`Reapply` on each XAML change), "inspector tree", "element picker", "player
  buttons read", "player buttons press", "player volume" and "player command" (every `PlayerBridge` call run on the
  interface thread), and since 2026-11-06 the four tree searches of the audit below: "player buttons tree search",
  "full-screen player tree search", "player display tree search" and "sharp artwork tree search". Since 2026-11-09:
  "interface refresh" (`ui_service`'s refresh: the buttons, menus, sidebar items and pages Ampify places, which was
  unnamed and so read as "no Ampify work"), and the steps of the theme tick ("theme tick: attach to the window",
  "...: Apple Music tweaks", "...: apply the theme", "...: light or dark mode"). The first tick also logs its length
  (`Themes: first tick, N ms on the interface thread`), a part of the start-up time. Add a marker to any other
  interface-thread path that should be named.
- Measured from 17 saved `AppleMusic.log` files (2026-11-06 to 09, freeze log on, Ampify loaded): 31 stalls, 29
  "no Ampify work" (before the refresh had its name) and 2 "theme tick" (1152 ms 2.3 s after load, 885 ms at 82 s).
  The start-up block is steady: 1.4 to 2.9 s around 2.5 to 4 s after the kernel loads, 19 stalls and 19.6 s in all in
  the first 15 s of the 17 runs. No name lookup or proxy detection reached 300 ms, and the playback guard logged no
  frozen song in those runs.
- The same setting times name lookups and the automatic proxy detection (`Network: ... took N ms`, with "on the
  interface thread" when the window waited) and follows each process's private memory (`Memory: <process> uses N MB`,
  then `grew to` at each new step of 512 MB). See "Where Apple Music waits" below.
- A beat is queued only when the previous one ran (`BeatGate`), so a frozen interface thread queues one closure, not many.
- Cost: about 5 queued calls a second and one thread waking every 100 ms (500 ms while no window is seen).
- Logic and tests: `src/core/ui_watchdog.*`, `tests/ui_watchdog_tests.cpp`. Thread: `src/win/ui_watchdog.*`.

### What Apple Music and Ampify cost (measured 2026-11-30)

Apple Music 1.1792.39942 on the album page of Daft Punk's Discovery, 1511x962 window, a 96 kHz stereo song, CPU in
percent of one core over 25 to 60 s (`Process.TotalProcessorTime`), per thread with the perf scripts of the notes.

| Case | AppleMusic.exe | AMPLibraryAgent.exe |
|---|---|---|
| Without Ampify, paused | ~1 % | ~1.6 % |
| With Ampify (Fluent and five snippets), paused | ~1 % (Ampify's threads 0.3 %) | ~1.5 % |
| Without Ampify, playing, window seen | ~35 % | ~2.5 % |
| With Ampify, no theme, playing | ~34 % | ~3 % |
| With Ampify, Album colors' moving background, playing | ~38 to 44 % | ~3 % |
| With Ampify, playing, window minimized | ~5 % | ~3 % |

- Playing with the window seen, nearly all of it is the `DWM Compositor Thread` of the process: Apple's own animations
  (the progress line, the play bar). Apple's home page alone holds ~20 % paused (its moving artwork).
- Album colors' moving background (Apple's `ImmersionLockup` behind the window, under the pages' acrylic) adds 4 to 9
  points. A plain translucent tint in place of the acrylic was not measurably cheaper (runs vary by ±3 points), so the
  look stays. Paused, it costs nothing.
- Memory varies by 100 MB and more from one start of Apple Music to the next, with or without Ampify (AppleMusic.exe
  290 to 470 MB private): no cost of Ampify's stands out of that. The agent grows by ~70 MB once an AutoMix mix made
  the second player, which it keeps.
- Work that only draws stops while no window is seen (`SeenTimer`, `src/win/presence_watch.hpp`): the lyrics follower,
  the top bar's layout, the mix label of the progress line, the accent check, the animations of the themes.

### UI-thread audit (static, not measured)

Work that runs on the interface thread and could block it for long, found by reading the code:

- `ThemeService` `WatchChanges` → `Reapply` on every change, and every element WinUI adds when `xaml.watcher` is on. The
  pass is already timed in the log ("Themes: pass after a change, N ms"). Measure with the freeze log before changing it.
- Visual-tree breadth-first searches by name, run on each player or lyrics event: `FindNamed` in `src/win/player_controls.cpp`,
  `src/win/apple_player.cpp`, `src/win/lcd_links.cpp` and `src/win/sharp_artwork.cpp`. Each one walks the whole subtree
  under the root it is given. This is the same kind of work as item 4 above. Next step: cache the found element per
  root (it is recreated only when the template changes) and measure. Each search now names itself in the freeze log;
  the cache waits for a stall line that names one of them.
- `element_picker.cpp` (inspector) hit-tests on the interface thread only when asked to pick.

### Stuck library agent (`apple.orphanAgent`, on by default)

- A killed Apple Music can leave `AMPLibraryAgent.exe` running. It holds the library, so Apple Music cannot open it
  (error 9039). Detection: an agent of the package runs and no `AppleMusic.exe` of the package runs.
- The launcher waits 10 s (`kOrphanGraceMs`) for the agent to leave, then ends it with `TerminateProcess`, on a
  handle whose image path it checks again first (an id can go to another process), and waits up to 2 s for it to be
  gone. A refused end is tried once per process id. It never ends an agent while Apple Music runs. It looks at launch
  (`ampify_launcher.exe`) and in the background launcher while Apple Music is closed. When Windows starts the launcher
  with each process (`--attach`), no background launcher runs, so only a launch through `ampify_launcher.exe` clears
  the agent: the attach path cannot, since it runs while an `AppleMusic.exe` is already there. A Start-menu launch of
  Apple Music itself is not covered.
- Logic and tests: `src/core/orphan_agent.*`, `tests/orphan_agent_tests.cpp`. Glue: `src/launcher/launcher.cpp`.

### Mitigations not implemented

Item 2 and item 3 would need the Apple Music process to be watched while it plays, and their effect verified on
screen. Neither was possible in this lane, so no kernel mitigation was added beyond the two settings above. Candidate
for later: a playback check (position still at 0:00 for N seconds while Apple reports playing) that offers to restart
the agent, after the freeze log shows the problem on real sessions.

### Where Apple Music waits (binaries and Apple's own logs, 2026-11-06)

Apple Music 1.1792.39682.0, read from files only (import tables, strings, a decompiler on `CFNetwork.dll`); CoreFP,
CoreADI64 and FairPlay were not opened.

- `AppleMusic.exe` is a shell (46 imported DLLs, no network, database or image decoding). The work is in
  `AMP.Services.dll`, `AMP.UI.Views.dll` and `AMPLibraryAgent.exe`.
- Apple's network library is `CFNetwork.dll` (Apple's CFNetwork ported to Windows) on raw Winsock (`getaddrinfo`,
  `gethostbyname`, `select`), SQLite for its cache and WinINet for the proxy. `AMP.Services.dll` also calls Winsock
  directly. Songs stream through WinHTTP in `CoreMedia.dll`, which is why the IPv4 fix also covers delay-loaded imports.
- **Synchronous WPAD.** A function of `CFNetwork.dll` reads Windows' proxy settings (`InternetQueryOptionA`, option
  0x4B) and, when "Automatically detect settings" is on, calls WinINet's `DetectAutoProxyUrl(buffer, 0x2000, 3)`
  (DHCP and DNS), which returns only once the network has answered. Who calls that function, how often and on which
  thread was not found (indirect call). The same file can run a PAC script synchronously ("Executing PAC file
  synchronously"). Ampify can time it and skip it (`apple.proxy = no-autodetect`, off by default: a company network that
  relies on WPAD would lose its proxy).
- `CoreMedia.dll` and `AVFoundationCF.dll` import blocking waits (`dispatch_semaphore_wait`, `dispatch_group_wait`,
  `dispatch_sync_f`); their thread is unknown. The agent has "SyncDispatchActionToMainThread" waits on its own main thread.
- Apple watches its agent itself: `AMPMediaAppClient` has `get_AgentIsHung`, `get_AgentPhase`, `get_AgentStatus` and
  `KillAgent` (`knowledge/winmd/AMP.Services.txt`). Not read by Ampify yet: first check the object is reachable from
  the kernel.
- Apple's ETW logs (`...\LocalState\Logs\SavedLogs\*.etl`, nine launches on one PC, possibly with Ampify loaded): the
  159 `ExecAgentCommandSync` calls and the 103 library reads never ran on the main thread (slowest command "play or
  queue", median 525 ms; library reads median 6 ms, at most 227 ms for 1763 songs). On the main thread,
  `DispatchIntentAsync` (a request to Apple's "Jet" JavaScript stack that builds the pages) took a median of 164 ms,
  12 of 200 over 1 s, at most 5 s; `ContentPageViewModel::TryLoadAsync` a median of 1.1 s. Those cover asynchronous
  work: they say how long a page takes to arrive, not that the window froze. Only the freeze log measures that.
- At start: `RunLibraryAgentStartUp` 402 to 453 ms, the agent's first iCloud sync up to 1.1 s, `wWinMain` 73 ms median.

Not to touch: the FairPlay key request behind the first song's freeze at about 15 s (CoreFP, forbidden; the playback
guard is the only workaround); the threads or waits of Apple's code (`dispatch_semaphore_wait`,
`SyncDispatchActionToMainThread`), without proof that they block; the library database and `ExecAgentCommandSync`,
which are not slow here; Jet's slow pages (Apple's server and JavaScript engine).

### Programs known to crash Apple Music

Reports on Apple's forums (2023 and 2024): 3Dconnexion's 3DxWare driver makes Apple Music vanish as soon as it starts
(fixed by adding `<ExecutableName>AppleMusic.exe</ExecutableName>` to
`C:\Program Files\3Dconnexion\3DxWare\3DxWinCore\Cfg\IgnoredApps.xml`); MSI Afterburner's on-screen display and
RivaTuner Statistics Server crash it (fixed by turning the overlay off for `AppleMusic.exe`). Ampify cannot repair
those from inside: `AppleMusic.log` names them once per start, and `ampify doctor` too, with the fix
(`src/core/reliability.*`). Afterburner alone is not named: its overlay is RivaTuner's (`RTSS.exe`), and without it
Afterburner draws nothing in other programs. `ampify doctor` also lists Apple Music crash dumps of the last 7 days
(`%LOCALAPPDATA%\CrashDumps`) and a library agent running without Apple Music.

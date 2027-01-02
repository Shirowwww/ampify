# Changelog

## Unreleased

- **Import playlists**, a new app in the Marketplace, brings a playlist from Spotify, Deezer or YouTube Music into Apple Music
  from its link, with its name, cover and order. Private playlists and liked songs come from a file. It asks you about the
  songs it is unsure of, and keeps the playlist up to date when the original changes. Thanks to YikNYak for the idea.
- **Spotify follows**, a new extension in the Marketplace, has the Spotify app of your PC play the song you hear in Apple Music
  without sound, so your Spotify history follows. It needs Spotify Premium and stays off until you have read what it means
  for your account.
- Extensions can create playlists and change those they made, look songs up in Apple's catalog, and read a file you pick.
- Sing, the playback speed, the equalizer and AutoMix work on a 5.1 or 7.1 output too, for songs in stereo.
- Click the Lossless badge: Apple Music also tells you if the song is in 16 or 24 bits, which it often left out. Extensions
  get it too, in `bitDepth`.
- Cards without a title no longer leave an empty space at their top.
- Every update opens the illustrated screen of its changes. The small ones, 2.0.2 included, still showed the older panel. It
  also comes back at the next start when Apple Music closed before showing it.
- The list of all changes is easier to read: each one says what it is, with its details under it. Releases you skipped
  show their date.
- `ampify report` says where Apple Music was each time it froze, to find freezes that come from Apple or from Windows.
- An extension only shows pictures from Apple, from your PC and from the sites it declares. Any other address is left
  empty, also when a declared site redirects to it: loading it could send out what the extension knows. Nothing in the
  Marketplace changes. If you write an extension that shows pictures of another site, add `network:<host>` to its
  permissions.

## 2.0.2 (2027-01-01)

Gives graphics memory back when you minimize Apple Music, and brings missing animated covers to Discord.

- Minimizing Apple Music no longer fills the graphics card's memory. It kept a little more each time its window was
  minimized or covered, then shown again. Some moving artworks, a little shorter than they say, also still filled it
  slowly. It happened without Ampify too.
- Discord presence 1.2.8 shows the animated covers that were missing on some albums, such as folklore and Short n' Sweet
  (#47): the free host now takes 2 MB at most, so a heavy one is made lighter. It also keeps them two weeks at most, so
  they are sent again before it deletes them.
- `ampify report` says how much graphics memory Apple Music holds.

## 2.0.1 (2026-12-30)

Stops Apple Music from freezing when its home page stays open for a long time.

- Apple Music no longer fills the graphics card's memory when it stays open on the home page. Each time a moving artwork
  started over, Windows kept a little video memory, up to several gigabytes in an hour, and the app could stop answering.
  It happened without Ampify too.
- The keys and tokens typed in an app's settings stay out of exports and profiles, like those of the extensions.
- The Marketplace shows the right theme when another one is put on during an install or an update.
- Uninstalling Ampify right after an update of Apple Music is no longer refused.

## 2.0.0 (2026-12-30)

See what a theme, a colour or a layout does before you choose it, in the settings and in the Marketplace, and look at your
listening in a new way.

### Settings

- The Look tab shows your choices instead of naming them: the themes by their picture, the playback bar, the sidebar, the
  corners and the gaps as small drawings. A small Apple Music beside them takes each one on as the pointer passes over it.
- A click keeps a choice, and Undo gives the last one back.
- A theme's variants are chosen there too, all in view, or follow Windows' light and dark mode.
- Three ideas made with your theme, each taken in one click.
- Back up everything to one file, and put it back in one click: settings, themes and extensions, and now your play
  history, statistics and bookmarks too. It is in the Advanced tab, with an Undo. Sign-ins and tokens stay on your PC.
- Reset, Reset all and Import of an element's settings can be undone.
- A setting can be a keyboard shortcut: click it, press the keys. Escape cancels, Delete clears. Keys that another
  setting already has are refused, with its name.
- Put the sidebar, your playlists and the playback bar's buttons in your own order on a small drawing of Apple Music, with
  its icons: the sidebar down the left, the buttons along the bottom. Drag one, or move it with the arrow keys, and Apple
  Music follows at once. What the bar has no room for is in its "…" menu. One button gives Apple's order back.
- The Look tab's mini player is drawn as the real one: the cover's colors and white controls, whatever the theme.
- The icons of the folded sidebar stay whole after you move an entry. They were cut on the right.
- The first time Apple Music opens with Ampify, you pick its look from pictures: Apple's own or one of five themes, with a
  larger preview beside them.

### Listening stats

- Listening stats 1.2.0 is a new page: your listening time in large, a wall of artwork where what you play most is the
  largest, your days and hours as charts that grow as the page opens.
- Share makes a picture of your week, your month or your year, square or tall, to copy or to save.
- With a large library, the page of an artist, an album or a song opens about ten times faster. Albums it could not find on
  Apple Music are found, and the arrow goes back from a song to the artist or album you came from.

### Themes

- A fluid background that moves with the music (#53): folds in the cover's own colours, pushed by the bass and the mids. In
  the Full-screen background snippet, pick Fluid, then one of five looks or your own with the sliders.
  It calms down in the quiet parts of a song and gets its full strength back in the loud ones.
- Themes can put it anywhere with `content: fluid(...)`, the whole window included, and set its style, speed, turbulence,
  viscosity, colours and more. The options are in the docs.
- Dialogs wear the theme: its page's color behind the buttons, its cards' behind the rest. They were the same grey in every
  theme, Ampify's and Apple's alike.
- Over an artwork background (Artwork colours, Glass, Artwork), dialogs, menus and the panels of extensions take the color
  of the cover, and change with the song while they are open.
- With the Artwork colours background, the cards of the settings and of the pages are a light veil over the picture. They
  kept the theme's solid color.
- For theme makers: `.dialog` and the names after it reach Ampify's own dialogs too, `.dialog-body` is what lies behind
  the title and the content, `--popup-background` colors the panels that float over the pages, `--card-background` lets a
  snippet color the cards, and `--art-surface` is the cover's color toned down for reading.
- Lyrics style 1.2.0 can brighten the lines around the one being sung, which Apple Music draws very faint.
- What stands out over a page, such as a slider's thumb, takes the theme's lightest color. It stayed grey or white.
- Fluent in light, with the moving background of Artwork colours: the pages stay light when you come from a dark theme.
  They turned grey until the window was resized.
- For theme makers: a see-through window on Windows' material gives its solid color as `--window-base`.
- With snippets and no theme, the page follows Windows' light or dark mode at once. It could stay light under white text
  for ten seconds.
- Going from no theme to Cupertino gives its accent to the buttons already on screen, which stayed blue until the page was
  opened again.
- Declutter hides Share on albums, playlists and artists too. `.share-button` names it on those pages.

### Extensions

- Discord presence 1.2.6 shows the very version playing (the explicit album, not the clean one of the same name), the cover
  you see in the player for your files and the covers you changed, and a new song's title, time and cover together, a
  second or two after it starts (#47).
- Discord presence 1.2.5: the button under the status reads "Play on Apple Music".
- New releases 1.1.0 has a new page: the release of the artist you play most in large, then the covers week by week. It
  marks what came out since your last visit, and lists what is announced.
- Play history 1.1.0 has a new page too, with a search, your days one after the other, and a button on each line that plays
  the song next.
- Your own music files have their cover in Play history, Listening stats and Bookmarks, and the button that plays them next.
  In Play history, a file listed before gets both the next time you play it.
- Play history finds the cover of a song that starts while its page is open, once it holds its 1000 plays too.
- Bookmarks 1.1.0 shows its covers, has an entry in the sidebar, and plays a song again from the very second you marked.
- Listening stats, New releases and Play history write numbers, dates and times as your language does.
- New releases has a name of its own in French, Spanish, Italian and Russian, where it was called like Apple's own tab.
- Song panel 1.5.3 no longer says "1 songs in your library".
- Sleep timer 1.1.0: a moon in the playback bar with 15 to 90 minutes or the end of the song, the time left, 15 minutes
  more and Turn off. The volume fades out over the last 20 seconds, then goes back to where it was. It no longer starts
  by itself with Apple Music, unless you ask for it in its settings.
- Keyboard shortcuts 1.1.0 (it was "Skip tracks from the keyboard"): choose the keys for next, previous, play and pause,
  volume, mute and the mini player.
- Playback speed: the Normal speed button keeps its frame when it can be clicked.
- Last.fm scrobbler 1.0.9 loses no play when 200 are already waiting to be sent.
- Skip list 1.1.4 imports a long list, where nothing came in.
- A long title with an emoji no longer keeps Play history, Bookmarks and Skip list from saving.

### Interface

- What's new has a new look after an update: the release as an album, its main changes as tracks with a small animation
  each, in your language. The full list is one click away, with the versions you skipped.
- Everything Ampify draws moves more smoothly: pages, cards and pictures come in with a short fade, a button of the
  playback bar grows as it turns on, and a panel goes from one song's colour to the next. Nothing moves with Windows'
  animation effects off.
- Ampify's dialogs are light under a light theme, even when Windows is dark, and follow a change of theme while open.
- The small grey texts of Ampify's settings and pages are easier to read.
- Going from one Ampify page to another in the sidebar no longer piles their names up at the top.
- With the playback bar at the bottom, the buttons on the right take no more room than the song on the left. The last ones
  go to the "..." menu, and Settings > Look sets which come first.
- With the buttons centred at the bottom, the progress line is longer, most of all in a narrow window, and a song given more
  room in the settings no longer squeezes it out.
- With the bar at the bottom, a long title goes on to the buttons instead of being cut beside empty room, and the star and
  the Lossless or Dolby badge stand next to the names. At the top, the artist gets the room Apple left on each side.
- With the bar at the bottom, a long artist or album name makes room for the times shown under the pointer. They were
  written over it. Cosy no longer shows them there when they are set to Hidden.
- The playback bar at the bottom stays centred while the window grows. It stood to the right for three seconds when the
  sidebar opened.
- After Cupertino's bar at the bottom, another theme gets its whole song display: it stayed narrow until a restart.
- In a narrow window, the volume button is whole again: the song's display covered half of it.
- Apple Music no longer closes by itself at start with a folded sidebar, several Ampify pages in it and a window of an
  unlucky height. Ampify then stayed off, taken for the cause of the crash, which it was.
- In a narrow window, the sidebar opens on Ampify's pages: it closed as soon as it opened.
- Settings: a search no longer leaves the lines between the groups it hides, a failed export says so, and the lists you put
  in order line up.
- Pictures of an Ampify page no longer stay blank when you open it from a page of Apple Music.
- The Repeat button no longer stays red once it is off.
- The album's animated cover moves in the mini player's album view too. Apple Music draws the cover in another place there,
  over a still video.
- With the bar at the bottom, the HR mark of the Hi-Res Lossless badge no longer covers the artist's last letter.

### Marketplace

- A new Discover page: large pictures first, then one grid that mixes what is popular, new and just updated. The search
  looks through everything.
- Each card says how many times it was downloaded, and its page when it was last updated.
- Update all, on the Installed tab, updates everything at once. What asks for a new permission waits for its own click. The
  tab also says what Ampify updated by itself in the last week.
- Try it puts a theme or a snippet on at once, with Keep and Undo while you look around. Undo gives back what you had.
- Once something is installed, its card turns it on and off, and the Installed tab has a way to its settings.
- Snippets and extensions are grouped by what they do: full screen, playback bar, artwork, lyrics, sound, what plays next...
  The Installed tab is grouped by kind, and the site by the same groups.
- The extensions that only change what is shown (Hi-Res Lossless badge, volume percentage, time under the pointer,
  animated cover) are listed with the snippets. They are still extensions, and still say what they may do.
- Its cards no longer show keywords in English.
- The switches keep the theme's color while an element is being turned on or off, instead of Windows blue.
- The search ignores accents, an element with an update waiting can still be turned off, and a trial can be undone after a
  restart.

### For developers

- `Ampify.i18n.number` and `Ampify.i18n.date` write a number and a day as the display language does.
- `accent` as the colour of a text, or as the background of a stack, row, layer or card.
- `Ampify.music.find` gives the page, the artwork and the colour of an artist, an album or a song by its name.
- `Ampify.picture.draw` makes an image of boxes, artworks and texts, to show, copy or save.
- Nodes take `enter` (how they arrive), `ratio`, `span`, and a grid `minColumn` and `maxRows`. An icon takes a `color`.
- A button, a switch or a slider inside a clickable card keeps its click: the card answered it too.
- `Ampify.i18n.time` writes an hour as Windows' clock shows it.
- New setting type `shortcut`, and `Ampify.keyboard.normalize` to read keys typed by hand.
- An interface holds up to 400 elements, where it was 300, and `Ampify.icons` has a `download` arrow.
- A catalog can give a second address that counts downloads (`counted`), and publish a `stats.json` beside it.
- Pictures and pages fade in, and cards give a little under the pointer, in every extension's page.

### Player

- Apple Music no longer keeps the processor busy once its full-screen player is closed: the moving background behind it
  now stops while it is not seen (about 70 % of a core before, 2 % now, music paused).
- The first song no longer goes silent after about 15 seconds when Apple Music's licence file has grown large (#54).
  Past 10 MB, Ampify renames it before Apple Music opens, and Apple Music starts a new one. It leaves the file alone when
  you have songs downloaded or no internet. Settings > Ampify > Advanced can turn it off.

### Fixes

- With a Windows contrast theme on, Ampify's themes and snippets step aside, so Apple Music stays readable. They come
  back when you turn it off.
- The names under the albums and playlists stay readable after you go back to Apple Music's own look. They turned black on the
  dark page.
- Apple Music no longer closes when a live radio plays on an AirPlay device.
- When Apple Music updates itself as you close it, Ampify is still there the next time you open it. You had to sign out of
  Windows first.
- Installing and updating work while another Windows user has Apple Music open.
- `ampify restore` and `ampify import` put everything back or change nothing. A damaged element is left out instead of
  stopping the rest, and names in Cyrillic, Japanese and other scripts are accepted.
- Extensions read libraries of up to 100,000 songs. They got nothing past about 25,000.
- An album open in the grid follows the window's width.
- When you show only a few lines of the lyrics, the next song keeps them too, even with as many lines as the last one.
- Two playlists with the same name keep their places when you move another one.
- A theme stays on while another program holds its file.

## 1.9.8 (2026-12-28)

Dolby Atmos or stereo on each audio output, themes that keep up with scrolling, and over a hundred fixes.

### Themes

- Scrolling with a theme on is smoother: a theme now reads the new rows alone, 20 times faster than the whole page.
- Apple Music no longer closes as a page opens with a theme on, and an album whose colours cannot be read opens.
- A theme with a broken `resources.xaml` applies without it, and a stray bracket in `user.css` loses one declaration
  instead of all those after it. Files saved as UTF-16 by Notepad or PowerShell are read.

### Interface

- Sidebar in your own order: the page you are on stays lit, and Playlists and the pinned items no longer come up closed
  or empty.
- The Marketplace no longer opens blank at the first click, does one thing at a time, and can empty a text setting.
- Settings: Reset keeps the value it gives, and no longer loses what you changed on another slider just before.
- Mini player: its buttons stay in place, a failing star no longer closes Apple Music, and the player opens again right
  after a close.
- Covers and animated covers missed while offline, or after a graphics driver restart, are asked for again.

### Sound

- Dolby Atmos on each output: pick stereo for your speakers and keep Dolby Atmos on your headphones, in **Settings >
  Ampify**, without restarting Apple Music (#52).
- AutoMix no longer mixes two songs when it cannot tell, offline for instance, whether they follow each other on an album.
- AutoMix 1.6.3 keeps two songs at one tempo in time, still mixes a song you moved forward, and waits for the end of a mix
  before Dolby Atmos comes back.
- Sing 1.2.1 uses Light where Studio cannot run, where it stayed silent. A model whose download was cut is downloaded
  again, and Studio comes back after the graphics card restarts.
- Playback speed and the equalizer keep working after several changes of audio output, and a bad sample no longer stays
  in the sound.

### Extensions

- Last.fm scrobbler 1.0.8 no longer stops after a play Last.fm refuses, and keeps a play until Last.fm has taken it.
- Discord shows the song again after Discord restarts, and a frozen Discord no longer holds the rest up.
- Listening stats 1.1.3 counts each day once when the clocks change, and shows very long titles.
- Song panel 1.5.1 reads the year from the album playing. Copy link 1.0.2 and Keyboard skip 1.0.2 still work when another
  program holds their shortcut.
- New releases, Play history, Skip list, Playback guard, Queue flow and Animated cover: smaller fixes.
- Discord presence 1.2.4 shows animated covers in full colour and as smooth as in Apple Music, for the whole loop.
  They were GIFs, at 15 frames a second at most and cut at 20 seconds (#47).
- Links, covers and searches use your country's Apple Music store, where they followed the language: with Ampify in
  English, everyone was sent to the US one (#47). Extensions read it in `Ampify.storefront`.
- Discord presence no longer shows another song's cover and links for a file of your own (#47).
- `Ampify.http.webpFromVideo` makes an animated WebP of a short video, as `gifFromVideo` makes a GIF.
- The log names an attribute that no part of an interface reads, a misspelt `onclick` for instance.
- An extension stopped while it makes an animated cover stops at once, and no longer holds the others up.

### Updates and data

- Updates are looked for again when the network was not there at sign-in, or while Apple Music stays open, and no longer
  stop at GitHub's hourly limit. An extension whose update fails keeps the version it had.
- Settings, extension data and AirPlay pairings survive a power cut, a full disk or a file another program holds.
- `ampify report` takes 0.3 seconds instead of 4, and `ampify doctor` 0.2 instead of 1.2.
- Ampify no longer takes its settings for empty when it reads them while they are being saved. Windows can then say for
  a moment that the file does not exist: a backup or an export made just then had no settings in it.

## 1.9.7 (2026-12-27)

Animated covers loop without stopping, and a line of lyrics lights up wherever you can click it.

### Extensions

- Animated covers start sooner and loop without stopping. They stayed still for ten seconds at each loop, and could at
  the start too, everywhere they show.
- The mini player's star no longer has a box behind it once the song is a favourite, only under the pointer.
- AutoMix turned on in the middle of a song, with the Atmos leveler off, now mixes the end of that song too. It used to
  start with the next one.
- Extensions that put a gate, a repeater or a flanger on the next song of a mix (`remix`) now have it on that song's
  beat. It was some 60 ms off.
- A mix whose volumes move at more than about forty points within a second no longer jumps ahead of them.
- Discord presence 1.2.3 looks for the cover of the very album playing. With several editions in Apple's catalog, it
  could take another one's (#47). Animated covers have one more host to go to when the others are down.
- Last.fm scrobbler 1.0.7 leaves "- Single" and "- EP" out of the album's name (#44).
- `Ampify.http.postForm` no longer gives up on a large file that takes more than some ten seconds to send.

### Other

- Lyrics: a line lights up under the pointer wherever a click on it counts, also between the words and their
  translation and between two lines, in the side pane and in full screen (#51).

## 1.9.6 (2026-12-27)

AutoMix, Sing and Playback speed now work with the Atmos leveler off, as it is by default.

### Extensions

- AutoMix works with the Atmos leveler off. It only saw Apple's player once something else had asked for the sound: the
  leveler, Sing or an equalizer. Without them it started, then never mixed (#48).
- Mini player: with the cover over the whole window, the favourite star stands above the controls instead of on the Up
  Next button, and hides with them (#49).
- Playback speed keeps the speed you left it at when Apple Music starts again. With the Atmos leveler off, the button
  said 1.25× and the song played at 1×. Turned on during a Dolby Atmos song, it now reaches the stereo songs after it.
- Sing, a speed or a display equalizer turned on for the first time during a song now works on that song at once.
- Discord presence shows albums of one letter, such as Ed Sheeran's "x": Discord refused them and kept the song before.
  Version 1.2.1 also keeps the cover of your own files when the picture is large.

### Other

- With headphones not connected yet as Apple Music starts, the leveler, AutoMix, Sing and the rest that works on the
  sound now start once there is an output. They stayed off until Apple Music restarted.
- A gain or an equalizer set from a MIDI controller, the remote control or an extension is heard with the leveler off.

## 1.9.5 (2026-12-27)

Songs no longer go silent as they turn lossless, and Discord shows animated covers again.

### Extensions

- Last.fm scrobbler 1.0.6 sends a song by several artists to the first one, "Coldplay X BTS" included: 1.0.4 was meant
  to, and still sent them all (#44).
- Discord presence 1.1.2 shows animated covers again: the free hosts they went to are gone or refuse them, so they now go
  to envs.sh. With the album hidden, "Apple Music" no longer takes its place as a third line (#47).
- Discord presence 1.2.0 can put a small Apple Music logo on the cover's corner, off at first (#47).

### Other

- With Apple's Sound Enhancer or equalizer on, a song could go silent a few seconds in, as Apple Music moved it from AAC
  to Lossless, until its volume changed or it was paused. Ampify now brings the sound back at once (#46).

## 1.9.4 (2026-12-27)

AutoMix now mixes as Apple's own does by default, and Dolby Atmos songs no longer stop the music at the end of a mix.

### Extensions

- AutoMix 1.6.2 mixes as Apple's own AutoMix does on a Mac by default: what was the Like Apple style is now **Auto**.
  Long blends, Short blends and the older DJ transitions are gone, and whoever had picked a removed style is on Auto.
  Albums stay unmixed, Dolby Atmos songs still mix, and Crossfade only and Off are still there. It needs Ampify 1.9.3;
  older versions keep AutoMix 1.6.0.
- A crossfade is again 12 seconds at most, and turns the current song's singer down as it leaves. AutoMix 1.6.1, out for
  a few hours, had lost both.
- AutoMix leaves classical music, opera, comedy and speech alone whatever the language of your Apple Music store, and
  keeps an album unmixed when some of its songs have guest artists.
- AutoMix no longer gives up on a pair of songs when you go back in the first one after it was too late for a mix, when
  the next song is missing from the queue for a moment, or when a last section fades for more than a minute.
- For extensions, `Ampify.config.get` gives the default when the stored value is one the manifest no longer takes, as
  the settings page already showed it.

### Other

- Apple Music's playback no longer stops dead now and then at the end of a mix out of a Dolby Atmos song.
- A mix called off just as Apple Music moved on to the next song could leave that song too fast or too slow for up to
  a minute. It is back at its own speed within two seconds.

## 1.9.3 (2026-12-26)

AutoMix leaves beta with a style that mixes like Apple's own.

### Extensions

- AutoMix is out of beta. Version 1.6.0 has a new style, Like Apple: songs go into each other where Apple's own AutoMix
  does it on a Mac. A song's last notes ring under the next one, and an ending that soon dies away goes into a reverb.
  Two songs that dance are brought to one tempo, in a style that suits them: pop breaks off into an echo or a reverb,
  rap goes round on its last beats, and dance music is chopped or rolled into the next drop. Thanks to
  TetraXE.
- For extensions, a mix can change the speed of both songs, up to 40 % (`glideTo`), draw volumes and filters as lines
  (`curves`), send the old song into a reverb (`reverb`), and let an echo grow and fade (`rises`, `lowPass`, `grow`,
  `fade`).
- A mix can also put effects on either song in time with the beat (`remix`): filters, a repeater, a gate, a flanger, a
  delay and a reverb.
- AutoMix no longer breaks off at the end of a Dolby Atmos song. The mix now ends two seconds before the song does, while
  its sound is still there.
- Animated cover can play while Windows' animation effects are off, with its new setting **Even without Windows'
  animations**. Without it the covers stay still, and the log now says why.
- The Last.fm scrobbler sends a song by several artists to the first one, as Apple's catalog names it.

## 1.9.2 (2026-12-26)

Sharper word-by-word lyrics, with every word on one row.

### Lyrics

- Word-by-word lyrics are as sharp as the song's title. Apple Music draws each word between two pixels, which left every
  line slightly blurred, the one being sung included.
- A word that Apple Music broke over two rows, at a hyphen or a space, now stays on one row, in background vocals too.
  The light ran back to the start of the line and the end of the word never showed.
- The Lyrics style snippet's blur no longer leaves a thin bright line across the words.

### Other

- Running `ampify_setup.exe` over an older version also replaces `BUILD_INFO.txt`, `README.txt` and `SHA256SUMS.txt`. They
  kept describing the old one.

## 1.9.1 (2026-12-25)

Fixes for the Marketplace, theme imports and what a theme leaves behind.

### Themes

- `ampify theme import --yes` keeps the theme it replaces until the new one works. A failed import deleted it, and so did
  importing a theme from its own folder.
- Resizing the window or the sidebar after removing a theme no longer moves the playback bar back to where the theme had
  put it.

### Extensions

- The Marketplace keeps its last good catalog when a network answers with a sign-in page instead.
- Marketplace pages no longer wait for an install running at the same time, and a download on a dead connection stops
  after a minute.
- Installing from the Marketplace works when `themes`, `extensions`, `apps` or `snippets` is a link to a folder on
  another drive.
- An extension's web requests stay on the hosts it declares: a redirect to another host is no longer followed.
- A card whose color changes under the pointer keeps the new one when the pointer leaves.

### Other

- Dragging the sidebar's entries into another order keeps a copy of a `sidebar.json` that could not be read, as
  `sidebar.json.invalid`. The entries it hid were lost.
- On the Ampify page, a setting you are led to twice in a row no longer stays highlighted.
- A folder with a broken name in `themes` no longer stops the `ampify` command.

## 1.9.0 (2026-12-24)

Every theme seen again with the snippets and settings on top, and what did not fit together put right.

### Themes

- An artist's page fades into the theme's own color under its picture. It ended in a grey block in every dark theme.
- Cinema: artist pages fill the whole width, and so does the color Artwork colours puts behind an album. Both sat in a
  box in the middle.
- The sidebar, the lyrics, Up Next and the Song panel match in Cupertino, Cinema, Artwork and Glass, with the same
  background and edge, and equal gaps around the Song panel.
- Library > Albums, Recently Added and Artists: the list starts right under its title, not a hand's width below.
- The mini player can be read with a light theme. Its text was black on Apple's dark background.
- An accent taken from a dark cover is made lighter where it was hard to read.
- The ∞ on the Up Next button is centered in its round and takes the theme's accent.
- An album with a moving artwork gives the page its own colors. The page kept those of the album or playlist before
  it.
- Artwork colours: with the moving background, the sidebar and the lyrics let it through like the pages, and Glass in
  its light scheme keeps light panels under its dark text.
- Artwork filters: Duotone uses the accent of the theme on, and the Song panel's artwork gets the filter too.
- Animated equalizer: more bars along the whole playback bar and behind the page, where they stood far apart.
- Minimal full screen: hiding the title also hides the "E" and "Dolby Atmos" beside it.
- Cupertino: the player's smallest width is now 880, below which its right end was cut off.

### Extensions

- The Marketplace and the other Ampify pages no longer keep the grey of the last artist or album opened.
- AutoMix: with Apple's Sound Enhancer on, mixes are no longer called off because the second player seemed to have
  drifted. Its copy was less than a sample away, which nobody hears.

### Other

- With the sidebar in an order of your own, Pinned items no longer opens empty on some starts.
- A song no longer plays to its end without the Sound Enhancer or the equalizer after a skip, as Apple Music could
  leave it.
- Apple's moving artworks no longer make some monitors go black for a moment as they come and go, with G-SYNC on for
  windows.

## 1.8.11 (2026-12-24)

Fixes for lyrics, albums and the centred player bar, and one setting less.

### Themes

- Cupertino: the glow of Artwork colours shows on the player, behind the song or on the whole bar. Only a thin line
  round the song did.
- Artwork colours: with the colour of the pages off, a Medium or Soft strength no longer paints them, and the settings
  say what each strength is for.
- Lyrics style: the blur around the sung line works with Apple Music 1.1795, in the side panel and full screen. The
  lines it should have blurred were cut off instead.
- Centred player bar: the progress line takes clicks over its whole length. Where it ran under the song or the buttons
  on the right, as in Cupertino, its ends did nothing.

### Extensions

- AutoMix: a song that repeats mixes into itself, round after round.

### Other

- Library > Albums, with an album's songs opening in place: no more frame around the album clicked.
- The same in Library > Recently Added and Albums: a click right after the page opens shows the songs in place too. For
  up to a few seconds it opened the album's page.
- The Song notifications setting is gone: Apple Music has its own switch, in Settings > General. Whoever had chosen
  "Only in the background" or "Never" gets them at each song again, unless that switch is off.

## 1.8.10 (2026-12-23)

One fix, for the Marketplace.

- The Marketplace opens again when many elements are installed. It used to say "Cannot read the state of Ampify:
  unreadable reply".

## 1.8.9 (2026-12-23)

A small release, mostly for AutoMix. It was tried on Apple Music 1.1795.15106, the version now on the Microsoft Store.

- AutoMix works with Apple's Sound Enhancer on (Settings > Playback). Its second player played the song without the
  effect, so every mix was called off with "the second player drifted".
- At a song change, Ampify could read and write a block of sound that Apple Music had already freed. It no longer can.
- A song can't be measured at an impossible level anymore, in stereo or in Dolby Atmos (one came out at 676 LUFS), and
  such levels already saved are ignored.
- A theme's script starts as soon as you choose the theme, stops when you leave it, and follows the theme's own settings
  at once. It used to wait for Apple Music to restart.
- If your 1.8.8 made Apple Music crash at every start, you had its first file, replaced within minutes. This version
  repairs it.

## 1.8.8 (2026-12-23)

Apple Music asks much less of the processor while a song plays, Sing works on Dolby Atmos songs, and the themes had a
round of care.

### Themes

- Settings > Look has two new choices, Space around the panels and Panel corners. They work in every theme that draws the
  sidebar, the pages and the bar as separate panels, and replace the settings only five themes had. A size you had chosen becomes the nearest one.
- Glass 1.7.0: the edge of each pane is drawn as light following its outline, smooth in the corners. It was a straight,
  jagged line. The light scheme gets the same glass.
- Palettes 1.4.0 goes from eleven color schemes to seven. Those that looked alike are gone.
- Artwork on the beat 1.1.0 also moves the cover in the Song panel. Themes reach that cover as `.panel-artwork`.
- Artwork on the beat, and any theme that uses `on-beat`, takes about half the processor time it did. The movement is
  the same.
- With the bar's buttons in the middle, skipping a song no longer draws a white line across the elapsed time.
- Console, and any theme that puts the buttons at one end: the progress line goes under the buttons when you ask for it.
- Cinema 1.4.2: the sidebar starts level with the pages.
- `filter: blur()` works on `::before` and `::after`. It blurs that layer's own picture, up to 35 px, and keeps its
  opacity.
- `on-song-beat` in an `animation` follows the beats Apple found in the song, stronger on the first of each bar. A song
  without that analysis moves with the bass.
- A theme's script can move its artwork with `Ampify.artwork.play()`, and `Ampify.music.beat()` tells it where the song
  is between two beats and when the next ones come. It can also give Apple's beats and the ones heard apart, for a
  script that wants to compare them.

### Marketplace

- `ampify build` and `tools/pack.py` put an element's translations in the catalog, so its name and description show in
  your language before you install it.

### Player

- The bars dancing beside the song playing move 60 times a second, where Apple Music redrew them at every frame of the
  screen. On a 240 Hz screen, a playing song now takes about a third of the processor time it took, with or without a
  theme.
- The icons at the right of the playback bar share one style, one line and one spacing, Apple's and Ampify's alike.
- Full-screen lyrics have no scroll bar. Scroll them, and every line shows until the song catches up, even when you
  chose to see only a few.
- Word-by-word lyrics with a soft edge: a word sung in several parts no longer lights up the wrong way round between two
  of them (#5).
- The lyrics in the Song panel are readable in the light scheme. They were white on white.
- Animated cover 1.1.0 also plays in the Song panel.
- Sing 1.2.0 takes the singer out of Dolby Atmos songs too, and they stay in Dolby Atmos.
- Explicit or clean 1.1.0 plays the version you want in place of the other one, where it used to skip the song. A song
  that exists in one version only plays as it is. Needs Apple Music 1.1795.
- With the Atmos leveler on, a Dolby Atmos song no longer starts too loud when the volume is low.
- Extensions can add a song to the queue with `Ampify.player.queue.add()`, read the whole queue before its panel first
  opens, and find a song's explicit or clean version with `Ampify.music.twin()`.
- After Apple Music crashed or was killed once at its start, AutoMix, Sing and artwork on the beat work again at the next
  one. Ampify was loaded in its window but not in the process that plays the sound.

## 1.8.7 (2026-12-22)

Covers can move with the beat, and the full-screen player opens in your theme's colors.

### Themes

- New snippet, Artwork on the beat: the cover in the bar, in the full-screen player and behind the window moves with the
  bass. You choose how much, how smoothly, and whether it sways.
- Themes can write `on-beat` in `animation` to move any element with the bass: a pulse as long as they like, or a swing
  from one side to the other. It adds to a slow drift on the same element.
- Cupertino 1.3.1: the artist, the times and the quality badge stay readable in the full-screen player over a grey cover.

### Player

- The full-screen player opens in the theme's colors, instead of taking them a few seconds later.
- Full-screen lyrics with a chosen number of lines above and below: every line stays sharp, and the lines move once from
  one to the next, even when backing vocals overlap them.
- AutoMix: a long mix over a looped last bar no longer loses the song that ends halfway through.

## 1.8.6 (2026-12-22)

Cupertino takes the look Apple Music has on the Mac since macOS 27.3, and pages change without a flicker.

### Themes

- Cupertino 1.3.0: an album's or a playlist's page takes its cover's color from top to bottom, with the sidebar and the
  player in a shade of it. The player is shorter and centred on the pages.
- Cupertino: with the bar centred, the progress line is longer, long song titles have about two thirds more room, and the
  quality badge sits under the star.
- Cupertino: the page's color eases from one album to the next instead of flickering, and the artist's name is white or
  black to suit the page, no longer red.
- Themes can write `own(0.4)`, the color Apple Music gives an element at the opacity you choose, and
  `light-dark(#000000, #FFFFFF)`, a color for each mode an element draws in.
- Slow gradients no longer show steps.
- Album and playlist pages no longer start with an empty strip in Cosy, Cupertino, Fluent, Glass and Greenroom.

### Player

- The song gets its room back when the bar grows wider.
- The icon an extension adds to the quality badge follows the light and dark modes.

## 1.8.5 (2026-12-22)

Fixes a crash.

- Apple Music could close by itself when a song started, paused or changed, because Ampify read the Windows media
  controls while Windows was updating them. Ampify now waits for Windows to announce the change.

## 1.8.4 (2026-12-21)

See which playlist a dragged song is about to land in, and scroll the lyrics without waiting.

### Sidebar

- Drag a song over the sidebar and the playlist about to take it lights up in the theme's colour.
- The folded sidebar shows its icons whole when Apple Music opens in a narrow window and you had set the sidebar's
  width.

### Song panel

- The lyrics scroll with the wheel as soon as the pointer moves onto them, or a quarter of a second after you scrolled
  the panel, instead of a full second.

### Themes

- Repeat, and the dots under shuffle and repeat, take the theme's colour from the start instead of Apple's blue.
- With the accent that follows the artwork, a black and white cover keeps the theme's own colour: buttons that were on
  looked greyed out.
- With the theme taken off, shuffle gets Apple's colour back at once.
- Cupertino 1.2.2: the pages have rounded corners.

### Other

- The installer no longer leaves the old programs beside the new ones.
- `ampify publish` and the esbuild step no longer run a `gh`, `node` or `esbuild` lying in the current folder.

## 1.8.3 (2026-12-21)

A sidebar that stays full, updates that cannot leave Ampify half installed, and documentation you can read in one go.

### Themes

- Changing the theme, or the sidebar's order, no longer empties Library and Playlists in a sidebar you put in your own
  order.

### Extensions

- Sing notices the next song every time, even when Apple Music hands it over in a way that looks like the last one.
- Playback speed 1.1.1 no longer opens its popup by itself when Apple Music starts.
- Last.fm scrobbler 1.0.3 counts each turn of a repeated song and songs whose length arrives late, and tells you when
  Last.fm needs you to sign in again, keeping your plays until then.
- Listening stats 1.1.2 makes room when its storage is full instead of losing what you play next.

### Other

- An update or a repair that cannot replace every file now puts the old ones back, so Apple Music always starts.
- Uninstalling stops with a message when Windows still starts Apple Music through Ampify, instead of removing the
  files it needs.
- A full disk no longer empties the settings file, an odd character in it no longer hides the settings that follow, and
  switching profile while Apple Music runs keeps the new settings.
- The command line only starts Windows' own copies of the tools it uses, wherever you run it from.
- The documentation is rewritten: about half as long, one subject per page, with the list of guides beside each one.

## 1.8.2 (2026-12-21)

Sing and AutoMix share the voice better: Sing's Light quality leaves the music alone between the sung lines,
and AutoMix turns the outgoing singer down so two voices do not clash.

### Sing and AutoMix

- Sing's Light quality takes the voice away only while someone sings. Between the lines the centre of a song is the
  music (a lead guitar, a pad, the snare), and it now plays as recorded instead of sounding hollow. Ampify asks Apple's
  analysis of each song where its voice is; a song without one keeps the removal on all along, as before.
- AutoMix turns the outgoing singer down over the first third of a mix, as Apple Music does on the iPhone, so two
  voices do not sing over each other. It uses Sing's light filter on the outgoing song, with or without Sing on, and
  leaves songs in Dolby Atmos alone. Plans ask for it with `voiceOut`; the kernel lists `voice-out` in its features.
- Sing no longer has an `automix-mixing` reason: only Ampify 1.5.0 ever gave it.

### Other

- For contributors: the source and test files sit in one folder per area (`src/core/player/`, `src/win/xaml/`,
  `tests/theme/`...), and the repository keeps the code and the docs written for users and contributors.

## 1.8.1 (2026-12-21)

Fixes from the first days of 1.8.0, most of them sent in by people using it: profile folders with letters beyond
ASCII, readable album pages under every theme, Cupertino's capsule, and popups that cut their text off.

### Themes

- Album and playlist pages stay readable under themes that hide Apple's tint, and the settings page lost its stray
  frame. Cupertino's "Colour of the page" has a new Apple choice that keeps Apple's own tint and mode.
- Cupertino 1.2.1: the capsule floats over the pages, so lists and settings run under it to the window's foot, and the
  song sits between the buttons with its progress line under the title.
- The thumb on the progress line shows whole again when a theme makes the line thicker.
- Theme makers can give a property back to Apple Music with `revert`, and know when Ampify's top bar takes the
  window's top (`--topbar-room`). A theme reloaded with `order: revert` now puts the item back in its place.

### Extensions

- "Show in list" in the Song panel opens the album or playlist the song plays from when the page on screen does not
  have it, instead of doing nothing (on Home it scrolled to the playlist's card).

### Other

- Ampify works again when the Windows profile folder has letters beyond ASCII, such as a Korean name: the Marketplace
  read and installed nothing there.
- Long popups, such as What's new, now scroll instead of being cut off at the bottom.

## 1.8.0 (2026-12-19)

A pass over the themes and the settings page: three themes go, the others are rebuilt on Fluent's layout, the settings
page puts each setting in one clear place, and the song panel and the Marketplace
cards behave in every one of them.

### Settings page

- The theme's own settings now sit right under the theme on the Look tab, where people look for them, instead of
  folded under Order. The playback bar, the sidebar (and its selection), the accent and the glass follow, then the
  settings of the snippets switched on, and Order comes last.
- The Window tab is now Behaviour, and Player is now Full screen. Behaviour has a row that leads to the sidebar's
  folding, which lives on the Look tab.
- A setting that does nothing with the others as they are is greyed out, with a line that says why: Cosy's artwork
  size or Cupertino's player width while the playback bar is at the top, the song's room on the bar too. Ampify works
  it out from the theme's own stylesheet, so themes from anyone get it without a new manifest field.
- Fluent's accent setting leads to the accent row, which sets it for every theme, instead of being a second control.

### Themes

- Paper light, Console and Mirror are retired. A copy already installed keeps working; they leave the catalog.
- Cinema 1.4.0: the playback capsule is as tall as Fluent's bar, so Play sits in the middle of it. The sidebar is no
  longer dimmed (it greyed the playlists), and stays black instead of taking the album's colour. The full-screen
  player's cover takes the theme's corners.
- Cosy 1.2.0: the playback bar is a card as wide as it needs, not a strip across the window; the sidebar takes the
  sheet's colour and the album page the theme's own wash.
- Cupertino 1.1.0: the sidebar starts level with the pages, the player is a taller capsule with a bigger cover and
  stays above nothing it should not hide, the search field is rounded all the way (the white line under it is gone),
  Centred has its own layout, and the lyrics pane is a rounded card. A new "Colour of the page" setting fades an
  album's page from its cover's colour, as on the Mac. The player's width goes up to 1800.
- Glass 1.6.0: a calmer rim, the cover blurred and brightened behind the panes, one tint for the sidebar, the pages
  and the bar, and a capsule as tall as Fluent's bar.
- Artwork 1.4.0: a "Blur of the artwork behind the panels" setting, the song on the bar without a box of its own,
  and a tall bar in Centred.
- Greenroom 1.4.0 and Palettes 1.3.2: the bar at the bottom is a rounded panel like the other two, and Apple's tint no longer
  colours the sidebar.
- Artwork colours 1.2.5: with nothing playing, the display no longer shows a pale slab.
- Animated cover 1.0.1: a new picture for the Marketplace card, which showed a spinning record.

### AutoMix

- AutoMix 1.5.0 mixes out of and into songs that play in Dolby Atmos and stays in Atmos, instead of skipping the mix.
  The second player keeps its Atmos stream to the end, and the next song gets its gain when it plays in another format.
- Short stabs between two songs no longer land on slow beats or rap, where they sounded like the sound cutting out.

### Sidebar and settings tabs

- The accent pill of the sidebar slides across the entries between, as on the Mac, and the settings tabs get the same
  sliding pill. Look > Sidebar selection brings back Apple's own if you prefer it. Thanks to TetraXE.

### Fixed

- The song panel docked beside the pages has rounded corners at the bottom too, a hairline edge that sets it apart from
  the page, and runs the whole height of the pages in a narrow window.
- A card of the Marketplace flashed bright white under the pointer in themes whose cards are opaque (Cinema, Cosy):
  the light is now laid over the card's own colour.
- With nothing playing, Apple's logo no longer floats in the middle of a playback bar that has the song at its left.
- In full screen, the sung line of the lyrics stays sharp: it sat one line below Apple's sharp band since Apple
  Music 1.1795.
- Taking a theme off shows again what it had hidden: the volume, lyrics and queue buttons no longer stay under the
  window's buttons until Apple Music restarts after a theme with the bar at the bottom. Thanks to TetraXE.
- Two Ampify commands run at once no longer share one file while downloading the catalog. Thanks to TetraXE.

## 1.7.3 (2026-12-15)

Dragging the sidebar's edge now keeps up with the pointer, and the player bar at the bottom stays where it is while
the sidebar changes width.

### Themes

- The player bar of the bottom and centred layouts no longer slides with the sidebar: the artwork and title stay a gap
  from the window's edge whether the sidebar is dragged wider, narrower, folded or moved to the right. Every theme
  that puts the bar at the bottom gets this without an update.
- For theme authors: `window-inset-left` and `window-inset-right` measure a side of an element's margin from the
  window's edge, when that margin reaches past the element's column. The `--bar-inset` and `--bar-inset-end` variables
  set the bar's distance from each edge.

### Other

- Dragging the sidebar's edge no longer freezes Apple Music at each step: the pages keep their width while the edge
  moves and take the new one when it is let go.

## 1.7.2 (2026-12-15)

Themes colour an album's Play button again in Apple Music 1.1795, and a new theme in the Marketplace makes Apple
Music look like the Mac app.

### Themes

- Cupertino 1.0.0, in the Marketplace: Apple Music as it looks on macOS Tahoe, with a glass sidebar, the player
  floating in a capsule at the bottom of the pages and red accents, in light and dark. A setting sets the player's
  width.
- Fluent 2.2.1: in light mode, an album page stays light and its title readable when the artwork is dark.
- `.album-play-button` finds the album's Play button again in Apple Music 1.1795, which draws it with another kind of
  button: themes give it their colours again.
- `.search-top-result` no longer matches the artist and album tiles below the top results, which put a grey square
  behind every round artist photo of the Search page.

## 1.7.1 (2026-12-15)

Ampify works again with Apple Music 1.1795 and no longer waits for a release to load in a new Apple Music build, the
playback speed now changes what you hear, and Ampify's own pages look and move like Apple's Settings.

### Extensions

- Playback speed 1.1.0: the speed you pick is the speed you hear. Before, Apple's player moved its clock at that
  speed but the sound stayed normal. A new "Keep the pitch" switch, on by default, can be turned off to let the pitch
  follow the speed, as a record played faster (#20). At a speed other than 1, a song in Dolby Atmos plays its stereo
  version from the next song on, as with Sing.
- For extension authors: `player.setRate(rate, { preservesPitch })` chooses whether the pitch follows the speed, and
  `player.preservesPitch()` says which choice is in effect.

### Other

- Apple Music 1.1795 is supported: its player, lyrics, commands and favourites moved inside the app and left Ampify
  off (#21).
- A new Apple Music build no longer leaves Ampify off until a release adds it. Ampify loads in any build whose player
  still has what it needs, says the build is not tested yet, and safe mode still turns it off after two crashes.
- The Ampify settings page uses Windows' own tabs, search box and accent buttons. Ampify's pages open with Apple
  Music's page transitions and take the header of Apple's Settings, so nothing jumps between the two (#23, #24, #25,
  thanks to TetraXE).
- `state.txt` stays whole when the launcher, the kernel and the command line write it at the same time: a Now
  Playing panel you removed no longer comes back after a start of Apple Music (#22, thanks to TetraXE).

## 1.7.0 (2026-12-13)

Sing runs faster on NVIDIA graphics cards, Fluent can keep Apple Music's own layout on the window's Mica, and after an
update Ampify shows what the new version changed.

### Extensions

- Sing 1.1.0: on a PC with an NVIDIA card, Studio gets an Engine row: Auto, DirectML, CUDA and TensorRT. CUDA (about
  1.6 GB) and TensorRT (about 510 MB more) download the first time you pick them, each file checked against a pinned
  size and SHA-256, and TensorRT then spends about two minutes preparing each model for your card, once. Auto, the
  default, takes the fastest engine already downloaded and never downloads anything itself. An engine that can't be
  downloaded or won't load hands over to the next one, and the popup says so; it also shows which engine runs and how
  long it takes per window. On an RTX 4070, TensorRT runs the precise model about twice as fast as DirectML (#19).

### Themes

- Fluent 2.2.0: "Rail and pages" gets a third choice, Apple layout. It keeps Apple Music's own look, bar at the top
  and no cards or margins, and lays only the pages on the window's Mica, like Windows' Media Player (#18).

### Command line

- `ampify sing install cuda` and `ampify sing install tensorrt` download the engines ahead of time. `ampify sing
  status` lists them, says which engine Auto picks for each model, and which one runs now with its time per window.

### Other

- After an update, a panel lists what the new version changed, once; Settings > Ampify > Advanced > What's new opens
  it again. Settings that came since your previous version, and Marketplace elements that joined the catalog since you
  last opened it, carry a "New" tag until you open them.

## 1.6.10 (2026-12-11)

AutoMix stops calling mixes off on PCs where its second player slowly drifts from Apple's, the playing song can be
dragged onto a playlist, and Fluent can lay its pages on the window's Mica.

### Extensions

- AutoMix: on some PCs (a laptop on its own sound chip), the second player's copy of the song slowly slid away from
  Apple's sound, by a frame every few seconds. Nothing of it can be heard, but the check took it for a copy gone
  wrong and called most mixes off as "drifted". AutoMix now follows the slide while the copy is not heard, and the
  log says by how many frames (#15).

### Themes

- Fluent 2.1.0: a new "Rail and pages" setting. Cards keeps the sidebar and the pages on their own layer, as before;
  Window material lays them straight on the window's Mica (or Mica Alt, or Acrylic), one surface from edge to edge.
  The play bar and the lyrics panel keep their frosted card (#18).

### Other

- Drag the playing song from the player's cover or title onto a playlist in the sidebar to add it there, as you would
  a row of a list.

## 1.6.9 (2026-12-08)

AutoMix now mixes when Apple Music started playing before Ampify loaded and on 48 kHz outputs, the Song panel opens
the album and the artist, and the sidebar can be made wider and its playlists put in your own order.

### Extensions

- AutoMix: when Apple Music had already created its player before Ampify loaded (a session restored at start, or
  playback started within the first seconds), AutoMix only found it after a pause or a skip, and songs left to play
  on were never mixed, with nothing in the log. Ampify now also finds that player at the next song change and mixes
  from there on; the volume leveler follows it too
  (#17).
- AutoMix: on a sound output at 48 or 44.1 kHz, the check that the second player plays exactly Apple's sound came out
  6 dB worse than at 96 kHz, and good mixes of bright, loud songs were called off as "drifted". The check now weighs
  the same at every rate (#15).
- AutoMix: a mix whose copy of the song is not confirmed is now called off before Apple's player is told to switch,
  so the song plays to its own end instead of being faded out early (#15).
- AutoMix 1.4.2: on slow songs, a mix could start 25 to 40 s before the end and skip a last chorus, because the
  planner counted back in bars (eight bars are half a minute at 60 bpm). It now also counts in seconds. A mix decided
  before Apple's player had loaded the next song, and that guessed it would play in Dolby Atmos, is decided again once
  the song is loaded.
- AutoMix 1.4.1: a song imported from your own files has no entry in Apple's catalog, and Ampify cannot mix into it.
  AutoMix no longer asks the catalog about such songs nor plans a mix into one, and says so once in its log.
- Playback guard 1.0.3: when Apple Music's window stops answering, the song's position stops too. The guard took that
  for a stuck song and sent previous and next to a frozen window; it now waits until the window answers again.
- Last.fm scrobbler 1.0.2: a play with no artist or title (a file with no tags) is no longer kept, where Last.fm
  refused it every five minutes and held back every later play.
- `Ampify.player.state()` gains `interfaceStalledMs`: how long Apple Music's window has not answered, 0 when it does.
- Song panel 1.5.0: the song's title opens its album, the artist's name (at the top and on the artist's card) opens
  the artist's page, and "Show in the list" scrolls the playlist or album on screen to the song.
- Discord presence 1.1.0: a button of your own, with the label and the link you choose, next to or in place of the
  Apple Music and song.link buttons.
- `Ampify.ui.goTo("album" | "artist" | "song")` opens the album or the artist of the song playing, or scrolls the list
  on screen to its row. A `text` element takes an `onClick` and becomes a link.

### Other

- The library sidebar can be made wider or narrower: drag its right edge (180 to 480 pixels); a double click gives
  Apple's width back. Kept in `apple.sidebarWidth`.
- The playlists under Playlists in the sidebar can be put in an order of your own, on the Order page of Ampify's
  settings (`apple.order.playlists`); Apple Music only lists them by name.
- `apple.libraryStatus = always` shows on every song row whether it is in your library (a mark) or not (+), where
  Apple shows it only under the pointer: on an artist's page, the songs you already have stand out.
- The album part of the play bar's display now opens the album's page, also for a song played from a playlist, where
  it showed the song in the playlist.
- Less work while music plays: Sing's state, read four times a second by the interface, no longer opens its files every
  two seconds, and `Ampify.storage` checks a value without building it.

## 1.6.8 (2026-12-05)

AutoMix keeps what it learns about a song, Chinese and Japanese lyrics lose the glow on every character, and a first
remote for HomePods and Apple TVs arrives.

### Extensions

- AirPlay remote (new, preview): a remote for a HomePod or an Apple TV on the local network, from a button of the
  playback bar. It shows what the device plays and sends play, pause, previous, next and volume. An Apple TV pairs
  once with the PIN it shows; a HomePod needs no pairing. Built from pyatv's description of the protocol and not yet
  tried on a device. Extensions get it as `Ampify.airplay` (permission `airplay.control`) (#6).
- AutoMix: a song's analysis is now kept on disk once Apple's catalog has sent it, so the songs heard before mix
  without a network, or when the catalog is slow to answer (#15).
- AutoMix: when a mix is called off, the song fades out over its last second and a half and the next one starts from
  its beginning, instead of jumping into the middle of the next song at the point the mix had planned (#15).

### Lyrics

- Word-by-word lyrics: Apple Music makes a word sung long grow and glow, letter by letter. In Chinese and Japanese,
  where each character is a word, every character got it. A new setting, "Glow on long words" (Settings > Ampify > Player,
  `apple.lyricsEmphasis`), keeps the glow except on Chinese and Japanese lines by default, or keeps it everywhere, or
  turns it off (#16).

### For developers

- `Ampify.cache`: JSON values kept across runs in their own files, 32 MB per element, the least used dropped first,
  with the `storage` permission.

### Other

- The install script explains what to do when Smart App Control blocks Ampify.

## 1.6.7 (2026-12-01)

AutoMix no longer stops the music for a moment when it calls a mix off.

### Extensions

- AutoMix: when the copy of the song it mixes from could not be checked right before a mix, AutoMix called the mix
  off and gave Apple's player back the end of the song. Apple's player answers that with a tenth of a second of
  silence, heard as the music stopping in the middle of the song. Apple's player now simply goes to the next song at
  the planned point, without the mix. Seeking, skipping or changing the queue still takes that switch back.
- AutoMix: Apple sometimes takes the old song out of the queue a second after the switch, instead of moving on by
  itself. AutoMix took that for a change of the queue and cut the mix short. It now knows it is the switch.

## 1.6.6 (2026-11-30)

A steadier first word in word-by-word lyrics, and AutoMix keeps its mix when the second player loses its place.

### Extensions

- AutoMix: when the second player moved to a new stream while a mix waited, the deck stopped checking its copy of the
  song and called the mix off, so Apple played on alone. It now finds its place again before the mix. When a copy
  still cannot be checked, the log says why, so that a report shows the cause.

### Other

- Word-by-word lyrics: a line's first word sung long ("You, you, you", "With|out") no longer drops at the end of its
  emphasis. Apple was already lifting it when Ampify took the line, and both lifts added up.

## 1.6.5 (2026-11-30)

Ampify does less while nobody looks at Apple Music, every theme went through a round of small fixes, and two
defaults change: word-by-word lyrics get the iPhone's soft edge, and a click on an album opens its track list in place.

### Extensions

- Sing: turned on while the next song was already loaded in Dolby Atmos, it could leave that song silent after a skip,
  its lyrics running ahead. Sing now waits for that song before asking Apple for stereo.
- AutoMix: in the full-screen player, the "Mixing" label stayed for a moment where the line was when a song with
  lyrics followed one without, or the other way round. It now moves with the line, sits halfway between the line and
  the buttons, and shows at once after a change of theme, where it could take up to a minute. On a light theme, the
  light that crosses the word no longer washes it out.
- Song panel: with the theme's background, the text and the cards follow the theme. Paper light showed white text on
  its cream panel.
- For developers: the `lyrics` component takes the theme's text colour when it is given none, as texts do, instead of
  white.

### Themes

- Cinema: with the bar centred, its capsule no longer runs over the sidebar's icons in a narrower window, and the song
  in it gets a little more room.
- Centred bar, every theme: the artist's line runs to the end of the song's display. It stopped where the title does,
  which cut names such as "Don Toliver — G" well short of the edge.
- On a light accent (Cinema, Palettes), the Lyrics and Up Next buttons show a dark icon while on, instead of a white
  one that vanished.
- Album colours on a light theme: the play bar is light glass over the moving background, and the display's glow is a
  light tint. Paper light's artist line nearly disappeared in the grey.
- Full-screen player: repeat, while on, takes the theme's accent, made readable on the player. Under Paper light it
  looked dimmer than shuffle switched off.

### Other

- New defaults, for settings never changed: word-by-word lyrics light up with the soft edge of the iPhone app, and a
  click on an album of the library opens its track list right in the grid. Settings already chosen stay as they are.
- Ampify's buttons in the play bar come back out of "···" as soon as there is room again. After a narrow moment (a
  theme loading, the window resized), they could stay folded at any width.
- With the window minimized, hidden in the notification area or covered, the karaoke lyrics, the top bar's layout, the
  AutoMix label and the accent check stop, and catch up as soon as the window shows again. The lyrics used to search
  the window for their view every second while a song played in the background.
- A kit without a `snippets` folder reloaded its theme four times a second. Fixed.
- A new song's artwork colours apply without writing the whole theme to the log again, and a colour Apple refuses is
  no longer tried on every pass.
- The freeze log (`apple.watchdog`) writes a minute's summary only when the window waited 0.1 s or more.

## 1.6.4 (2026-11-29)

Double clicks on a song land on that song even right after the mouse wheel.

### Other

- Lists and pages: a press stops a list still gliding from the mouse wheel. Apple eases each turn of the wheel over a
  few tenths of a second, and a double click begun meanwhile played nothing, or the song that slid under the pointer,
  often the one above.

## 1.6.3 (2026-11-29)

A plain or pure black background for the full-screen player, steadier emphasised words in the lyrics, and a safer
start to AutoMix's mixes.

### Extensions

- AutoMix: a mix only starts on a copy of the song that matches what Apple plays closely; a looser one is searched
  again, then the mix is skipped and Apple plays on as usual, instead of risking a mix at the wrong level.

### Themes

- New: Full-screen background. Apple's full-screen player on pure black, which leaves the pixels of an OLED screen
  off, on dark grey, on a dark colour of the song's artwork, or on a colour of your own, instead of its moving
  artwork.

### Other

- Word-by-word lyrics, soft edge: a long word Apple emphasises (it grows and glows) settles back in its line without
  dropping a few pixels once the emphasis ends.

## 1.6.2 (2026-11-26)

Animated covers play in the play bar and the full-screen player, the spinning record turns in full screen too, and
the soft edge of word-by-word lyrics now looks like the iPhone app.

### Extensions

- New: Animated cover. The album's animated cover, which Apple only shows on album pages, plays over the artwork of
  the play bar, the full-screen player and the mini player, with a switch for each place. It is drawn like a picture,
  so it keeps the artwork's rounded corners and turns with Spinning artwork. A video Windows cannot play leaves the
  still cover in place.
- Mini player: the animated cover moved to the Animated cover extension. If you had it on, turn on Animated cover.

### Themes

- Spinning artwork: the full-screen player's artwork turns too, with the same grooves and settings, and a new setting
  leaves the full-screen player alone.

### Other

- Word-by-word lyrics, soft edge: the next word stays dark until it is sung, and each word rises over about a second
  from its start, as on the iPhone, instead of Apple's quick, stepped lift.
- Word-by-word lyrics: lines Apple writes from right to left, such as Arabic, no longer light up backwards.

## 1.6.1 (2026-11-24)

Dolby Atmos songs start at the right volume, the song panel tells more about the sound, and a docked panel no longer
cuts off a playlist's buttons.

### Extensions

- Song panel: "The sound" card can also give the energy, danceability, acoustic and vocal shares and the loudness of
  the song, each fact with its own switch in the extension's settings, in two columns that line up. A song Apple
  gives no tempo for gets one from its beats.

### Other

- Side panels: Apple's sidebar folds to its icons while a panel takes its column in a narrower window, as it does for
  Apple's own lyrics pane, so a playlist's buttons are no longer cut off.
- Atmos leveler: a Dolby Atmos song heard for the first time no longer starts loud and then fades for two minutes. It
  keeps the gain it starts at, or goes down if it is louder than most, and gets its own level from the next play.
- Atmos leveler: a Dolby Atmos song that follows a stereo one no longer starts with a loud burst. Windows plays the
  first moment of a new Atmos stream too loud, and Ampify's fade now covers it from the very first sound.

## 1.6.0 (2026-11-24)

AutoMix (beta) mixes like a DJ, songs play faster or slower, Queue flow orders what comes next so each song leads into
the next, the song panel tells the tempo, key and mood of the song playing, and Apple's mini player gets Ampify too.

### Extensions

- New: Playback speed. A play bar button sets Apple's player from half to double speed, with a slider and presets,
  keeping the pitch. The speed holds across pauses and songs until it is set back to normal.
- New: Queue flow. A play bar button sorts the songs to come so that each one leads into the next, from Apple's own
  analysis of every song: close tempos, keys that sit together, no jump in energy or loudness. A second click puts the
  queue back as it was.
- New: Explicit or clean. Plays one version of the songs Apple has in both, explicit or clean, and skips the other one
  when it comes up. Songs Apple marks neither way always play.
- Song panel: a "The sound" card gives the tempo, key and mood of the song playing, from Apple's own analysis.
- New in the Marketplace: Play history, every song played on this PC, stations such as Discovery included, which Apple
  Music keeps no history of.
- New: Mini player. A shortcut (Ctrl+Shift+Alt+M by default) opens and closes Apple's mini player from any program, its
  window can be see-through (down to 50 %), a star beside the song makes it a favourite, and the album's animated
  cover, which Apple only shows on album pages, plays over its artwork (#12). Off by default: turn it on in the
  Marketplace.
- New snippet: Minimal mini player. A compact window, down to the song, whose progress line and buttons show over it
  under the pointer; and the title, times, volume, lyrics and Up Next buttons or Apple's moving background hidden,
  one switch each. Themes get the same window with `--mini-window: compact`.
- A snippet's `:root` variables that Ampify reads (`--panel-radius`, `--artwork-veil`) now reach it: Corners' square
  corners reach the panels of extensions.
- The Hi-Res Lossless badge shows in the mini player too (#12), and a play bar button an extension shows in Apple's
  full-screen player (`player: true`, as Sing does) shows in the mini player as well, right of the song.
- `Ampify.ui.miniPlayer` opens, closes or toggles Apple's mini player and asks things of its window (see the extension
  API), and themes reach its parts by name (`.mini-artwork`, `.mini-title`, `.mini-controls`... in the theme names).
- Ampify's tray icon has a "Mini player" entry.
- AutoMix mixes more like a DJ, with fewer fades. Each pair of songs draws its own way from one to the next, the same
  every time that pair plays: the next song in stabs on its beats until it drops, a drop under a bridge without bass,
  the crossover (the next song rising to full over two beats), or the current song's last bar rolled faster and faster
  into the next song's drop, darkening and ringing on as an echo over it while the next song creeps in, thin, under
  its half beats (half a bar, on half beats, for a slow song). When that last bar is sung or already fading out, the
  roll takes one up to eight bars earlier, even before a song's own fade-out if it cuts no singing. Songs whose keys
  clash are never heard both in full.
- An echo out goes as a roll does: the next song creeps in, thin, over the current song's last two bars (the last one
  for a slow song) while the current one darkens, bass and all; on the bar the current song stops into an echo heard
  over the next song's drop, its repeats on that song's beats. A song that ends on a hit goes into the next one with
  a one-second crossfade under its last ring instead of a cut. A crossfade into a quiet intro lands the next song's
  drop where the current song has faded out, instead of leaving seconds of near silence, and a next song much louder
  than the soft end it follows comes in muffled and rises over a second and a half.
- While AutoMix mixes, the part played of the progress line glows and "Mixing" shows under it, a light passing over
  the word, as Apple Music does on the iPhone. It comes a few seconds before the song changes, so the old song's line
  shows it as the new one's does. It shows in every play bar layout and in the full-screen player; where the bar
  holds the song's display, or has no room under its line, the word takes the artist line's place.
- AutoMix stays out while Apple's player plays faster or slower than normal.
- AutoMix is marked as a beta in the Marketplace: it mixes most pairs of songs well and is still getting better.
- `Ampify.player.setRate(rate)` and `rate()` set and read Apple's player speed, `Ampify.music.analysis(ids)` gives
  Apple's audio analysis of catalog songs (tempo, key, loudness, energy, mood), `queue.move(id, beforeId)` moves an
  entry still to come, and `state().track` gives `catalogId` and `contentRating` (see the extension API).
- A slider writes its value with the decimal comma of the language (1,25 in French).
- The Marketplace fits its cards in French: Details is an icon beside the settings one, and the state an element's
  button already says (on, off) is no longer written beside it.

### Other

- Word-by-word lyrics can light up with a soft edge, as the iPhone app draws them (#5): in Ampify's settings, set
  "Word-by-word lyrics" to "Smooth, soft edge". The crisp edge stays the default. A paused line now keeps the edge
  it had instead of going back to Apple's steps until the next line.
- At another speed, Ampify's clock of the song follows the player: the lyrics it fills and the position extensions
  read no longer fall behind and jump each second.

## 1.5.9 (2026-11-24)

Hi-Res Lossless songs say so again, the romaji of Korean and Japanese lyrics fill smoothly in a narrow window too, the
Marketplace search keeps every letter you type, and AMPLibraryAgent no longer crashes at startup on some PCs.

### Extensions

- New: Hi-Res Lossless badge (#12). Apple Music for Windows calls every lossless song "Lossless", even a 24-bit
  192 kHz one. With this extension on, a song above 48 kHz says "Hi-Res Lossless" (in Apple's own words for each
  language) in the badge under its title, in the flyout that badge opens and to screen readers, with "HR" after
  Apple's Lossless mark. Other songs keep Apple's badge. It is off by default: turn it on in the Marketplace.
- `Ampify.player.state().track` gives `sampleRate` and `bitDepth` (0 when unknown), and
  `Ampify.ui.playbar.audioBadge({ label, icon })` changes what Apple's audio badge says (see the extension API).
- The search box of the Marketplace, and any text field of an extension, no longer drops letters, jumps to the start
  or loses the focus while you type (#12).

### Other

- Romaji filled word by word in a narrow lyrics pane too: there Apple Music draws them in a layer of their own, which
  Ampify did not look into, so they kept Apple's stepped fill (#5).
- AMPLibraryAgent could crash while Ampify started in it, when Windows freed an audio codec at that very moment.

## 1.5.8 (2026-11-22)

AutoMix no longer plays the end of a song too loud, calls off fewer mixes and can mix a song up to its last half
second. An album can open in its own colours, the album panel is easier to use, the romaji of Japanese lyrics fill
word by word, and Sing says when the graphics card is too slow for Studio.

### Extensions

- AutoMix no longer plays the end of a song too loud (#10). Two causes are fixed:
  - When its search for Apple's sound took long, the second player's copy of the song could go on air before it was
    compared with what Apple played, so a copy found at the wrong spot could start the mix at the wrong level. The
    mix now starts only on a copy measured to match, and is skipped otherwise: Apple plays on as usual.
  - Just before a mix, the second player could move to another version of the song, at a higher sample rate, and
    open a new sound stream that Ampify took for Apple's. That song then played as decoded, at full volume, until the
    mix ended: 19 dB over the music with Apple Music's volume at 20 %. A new stream now counts as Apple's only when the
    switch to the next song is due, and one the mix cannot use is kept silent and ends the mix.
- AutoMix calls off fewer mixes:
  - Its two players resample a song from slightly different points, so its copy of the song can lie up to half a
    sample from Apple's. On bright songs that looked like a wrong copy, and the mix was called off. AutoMix now also
    looks for Apple's sound between samples, and compares the two below 2.5 kHz.
  - Apple's player sometimes stops answering for up to half a second, often right at the switch to the next song. A
    switch delayed that way was taken for a failed one; AutoMix now waits until the song is half a second past its
    end. The mix also gets its volumes ahead of time, so it stays in step through such a pause.
  - Apple Music sometimes moves its queue on by itself right at the switch. AutoMix took that for a skip, stopped the
    mix and started the next song from its beginning. It now counts as the switch.
  - A mix into a song that is not in Apple Music's catalog, such as a local file, cut the current song seconds before
    its end, because Apple plays those songs with another player. AutoMix no longer plans one.
- A mix had to end at least three seconds before the end of the current song, so the last seconds of a song that
  stops dead were never part of one. It can now run to less than half a second from the end.
- On the beat, the next song lands on its point more often. One late switch, or a next song that starts with a moment
  of silence, no longer shifts the timing of the mixes after it. When the switch still comes a few milliseconds late
  in a mix where the current song is sped up or slowed down, that song is moved back into step over a second, at the
  same pitch.
- Sing: on a graphics card that takes longer than the model allows for each window, the singer's voice came back for
  a moment every second, in karaoke and in vocals-only mode alike (#9). Sing now times the model and, when it keeps
  falling behind, plays Light instead and says so: "Studio is too slow on this PC, Light plays instead". Studio is
  tried again when it is picked again or when the other model is chosen.
- `Ampify.audio.sing` gives the new reason `too-slow` (see the extension API).

### Other

- An album can open in its own colours (#7). "Click on an album" has a third choice, "Shows its tracks, in the album's
  colours": the panel takes the cover's most common colour as its background and, for its text, one of the cover's
  colours that reads on it, or black or white, as iTunes 11 did.
- The album panel of Library > Albums scrolls with the mouse wheel, shows a speaker on the song that plays, names a
  compilation after its album artist, and opens in one click on a tile that is partly out of view (#7). A right-click
  on one of its tracks offers Play, Play Next, Play Later and Open album.
- With Show Pronunciation, the romaji under Japanese lyrics fill smoothly with the words they spell, instead of the
  whole line falling back to Apple's stepped fill (#5).
- The accent colour now reaches the focus line of the search box and other text boxes (#11).

## 1.5.7 (2026-11-19)

Word-by-word lyrics keep to the song again: the fill no longer steps back, and it takes over at once when the lyrics
panel opens.

- Apple Music gives the song's position about once a second, and Ampify read each value a little late, by a delay that
  drifted and then fell back. Each fall moved the word-by-word fill back by up to a quarter of a second, every few
  seconds, while Apple's words rose ahead of it. Ampify now keeps counting through a value read late: the fill stays
  within about 50 ms of Apple's timing and never steps back.
- Closing and reopening the lyrics panel left Apple's own fill on screen for up to 15 seconds before Ampify's took
  over. It now takes over within a second or two.
- Each line of the lyrics is matched by the start time Apple gives it, so two lines of the same length in a row are
  never mixed up.

## 1.5.6 (2026-11-19)

Sing can now keep the singer alone, its button is in the full-screen player, and a change of volume is heard at once.

- Sing 1.0.2 has a Vocals only switch beside Karaoke: the music goes and the singer stays, in Light and in Studio, with
  a slider for how much of the music is left.
- Sing's button is also in Apple Music's full-screen player now, just before the lyrics button, and it lights up while
  Sing is on. A popup opened from there shows over the player.
- With Sing's Studio on, a change of Apple Music's volume took about 3 s to be heard, the time Studio holds the sound
  back. It is now heard at once.
- In the full-screen player, skipping several songs quickly could leave the lyrics with no line above the one being
  sung, until the player was opened again. The lines before the sung one now always show, as set in "Lyrics lines
  above".
- Extensions: `playbar.addButton({ player: true })` also shows a button in the full-screen player, and
  `Ampify.audio.sing.set()` takes a `music` level beside `voice` (`voice: 1, music: 0` keeps the singer alone).

## 1.5.5 (2026-11-18)

AutoMix can now leave a song on an echo, on its own ending or on a looped bar, its fades keep time again, and two bugs
are fixed.

- AutoMix 1.2.0 has new ways to go from one song to the next, picked from Apple's analysis of the two songs:
  - An echo out, for songs with a beat that cannot share a tempo: the current song thins out over its last bar, its
    last beat goes into an echo, and the next song lands on the bar while the echo rings on over its first bars.
  - Natural endings: a song that stops on a hit, or lets its last note die away, is heard to its very end, and the
    next one comes in after a breath (a short one after a hit, into a song that starts strong), with the silences
    between them cut short.
  - Bar looping: a song that stops on a hit and shares the next one's tempo can loop one of its last bars, one its
    singer is not on, while the next song comes in on the beat, rather than mixing over its last lines.
  - Filters: in a mix on the beat or a crossfade, the next song comes in muffled and opens up while the current one
    thins out.
- AutoMix's fades no longer fall behind. AutoMix changes the volumes about every 10 ms and each change takes 20 ms to
  arrive, but each one waited for the one before it to finish. A fade over a bar therefore played slower than planned,
  and what came after it, such as the swap into the next song, came up to 1.3 s late, off the bar. Each change now
  starts from wherever the previous one has got to.
- With Sing's Studio on, the end of a mix could stop dead, and that missing end came back at the start of the next
  mix. Studio plays everything 2.8 s late, and AutoMix's second player, which carries the old song, stopped at the end
  of that song before those 2.8 s were heard. It is now paused there instead, which keeps its sound going. A skip, a
  pause or a seek during a mix now lets go of what Studio still holds of the old song at once.
- Closing Apple Music twice within a few seconds of opening it no longer turns Ampify off at the next start. Safe mode
  counted every launch that ended before its 8-second health check as a failure; a normal close now clears the count,
  since a crash or a hang never gets there.
- Extensions: an AutoMix plan can cut from one song to the next, filter both songs, throw an echo and loop a bar
  (`echo`, `loop`, keys of seven numbers); `Ampify.automix.state().features` says what the kernel takes.

## 1.5.4 (2026-11-18)

Two crashes when Apple Music closes are fixed.

- Apple Music could crash as it closed. When it exits, Apple Music shuts its interface down first, then runs the work
  still waiting on its interface thread, and a timer of Ampify's top bar asked the closed window for its content
  there. Ampify now sees the interface end and leaves it alone from that moment, for every timer and queued task.
- With Sing's voice model loaded, AMPLibraryAgent.exe crashed each time Apple Music closed. Nothing was lost, but
  Windows recorded a crash every time. Sing no longer frees the model while the process ends.

## 1.5.3 (2026-11-18)

Word-by-word lyrics now fill smoothly, a click on an album of your library can open its tracks right in the grid as
iTunes did, and two bugs are fixed.

- Smooth word-by-word lyrics (#5). Apple Music moves the fill of a word in small steps and leaves the end of a word
  dark until the next one starts. Ampify now lights each word at the screen's pace as it is sung, whole by its end, in
  the side panel, the full-screen player and the mini player. It is on by default; Ampify's settings, Player >
  Word-by-word lyrics (`apple.lyricsFill`), give Apple's own fill back. A line Ampify cannot match to the song keeps
  Apple's fill.
- Album track lists in the library grid (#7). With Ampify's settings, Window > Click on an album > Shows its tracks
  (`apple.albumClick`, off by default), a click on an album in Library > Albums or Library > Recently Added opens a
  panel under its row and slides the rows below down: the cover, Play, Shuffle, Open album, and the tracks in one or
  two columns, with a heading per disc for an album of several. A double-click on a track, or a click on its number,
  plays the album from there. Escape or a second click closes it.
- The mini player no longer shows a black bar with the window title once a theme is applied (#8).
- Apple Music no longer crashes while it closes after it was minimized.
- Extensions: `Ampify.library.tracks()` gives each track its `trackNumber`, `discNumber` and `albumId`.

## 1.5.2 (2026-11-17)

Sing works on your own song files, its Light quality is rebuilt, and AutoMix can mix songs that have a Dolby Atmos
version.

- Sing on local files. Apple Music plays the songs of your library files with a player of its own, not the one it
  uses for streaming, so Sing did not see a skip or a pause there: Studio could go silent, or play the last seconds of
  the previous song over the next one. Ampify now follows that player too. A skip drops what Studio held, and playing
  again after a pause goes on from the same spot. The time Apple Music shows for a local song is not yet held back by
  Studio's delay, as it is for streaming.
- Sing's Light quality is rebuilt. It used to keep each channel minus their middle, which put the two sides out of
  phase and left the music hollow. It now turns each frequency down by how alike the two channels are, with a delay
  of 5.8 ms, and leaves mono songs alone. On 46 clips of the MUSDB18 test set, the voice left drops from -9.4 to
  -15.8 dB and the music comes out much cleaner (its SDR goes from 1.0 to 6.3 dB).
- AutoMix 1.1.0 can mix songs that have a Dolby Atmos version: its new "Mix Dolby Atmos songs in stereo" setting, off
  by default, asks Apple Music for their stereo version while AutoMix is on. A song already playing in Dolby Atmos is
  never switched under way. Extensions get the same through `Ampify.automix.preferStereo(want)`.

## 1.5.1 (2026-11-17)

Sing's Studio gains a precise voice model, keeps up with pauses and skips, runs on far less of the processor, and
AutoMix mixes with it on.

- Sing and AutoMix see Apple's player again after Apple Music starts. When it opens, Apple Music restores the last
  session and often makes its player before Ampify is in: pauses and skips then went unseen, so Sing played the end of
  the previous song after a skip and AutoMix planned nothing. Ampify now finds the player by the first command Apple
  sends it.
- Sing's Studio quality works out only the part of each window that is new, which takes about a sixth of the processor
  time it took (20 ms instead of 125 ms per pass on a recent PC), and the model now gets 0.5 s of margin instead of
  0.3 s. It runs the model once when it loads it, so the first song does not wait for it.
- Studio and pauses: playing again goes on from where the sound stopped, at once, with no second of silence and no jump
  back of the position. A skip, a move in the song, or a song at another sample rate no longer lets a moment of an
  older song through, and the last second of a song is heard when nothing follows it.
- Sing no longer silences Apple Music on Dolby Atmos songs. To get a stereo stream it switched the song playing to its
  stereo version, and Apple Music does that badly: the song went on in silence with its position running three to
  four times too fast, song after song, until something else was played. Sing now asks for stereo versions only
  where no Atmos song is under way: when Apple Music starts playing, or while a stereo song plays. A song already in
  Dolby Atmos stays so, and Sing waits for the next stereo one. Turned off, Sing gives Dolby Atmos back at once.
- AutoMix mixes with Studio on. Both songs of a mix are held back alike, and the second player plays on until the end
  of the old song's fade has been heard. Before, AutoMix stood aside, or Sing dropped to Light mid-mix and gave the old
  song its voice back. With Sing on, songs that have a Dolby Atmos version are mixed too, since they play in stereo.
- Sing's Light quality takes away what both channels share between 150 Hz and 12 kHz. Measured on two songs split by
  Studio, about 5 dB less of the voice is left and the music changes less; a sound on one side alone keeps half its
  level in that band.
- Studio leaves the graphics card when it has not been used for two minutes, and the journal says when the model ran
  late and let the voice through. The journal's memory lines say how much of a process is in RAM: the graphics
  card's memory Studio uses counts in the private bytes Windows reports, never in RAM.
- Sing 1.0.1 saves its slider once it rests, not at each step.
- The lyrics blur keeps the songwriter credits at the end of a song sharp.
- Studio's voice model is now the same Voc_FT with its weights in float16: it runs in 36 ms instead of 61 per pass on
  the graphics card, its download weighs 33 MB instead of 67 (58 MB in all for Studio), and its output differs from
  the original's by about -58 dB. Studio's files are fetched once more after the update.
- Sing's popup is clearer: a karaoke switch, a status line with a dot (a ring while it gets ready, a bar while it
  downloads, the reason in colour when Sing cannot run), the voice in per cent, a line saying what each quality does,
  and the size of Studio's first download. Extensions get the same per cent: sliders take a `unit`, and
  `Ampify.audio.sing.state()` says whether Studio's files are `installed` and their `downloadSize`.
- Studio offers a second voice model, Precise: Kim's Mel-Band RoFormer, chosen under Studio in Sing's popup.
  Measured on ten MUSDB18 songs as Sing streams them, it leaves about 0.9 dB less of the voice than the standard
  model (11.1 dB against 10.3). It holds the sound back 2.8 s instead of 1.3, runs in about 57 ms per second of music
  on a recent graphics card, uses about 1.6 GB of its memory and downloads 465 MB once. It was exported again for DirectML,
  where the published export gave wrong vocals, and runs three times faster than it. The standard model stays the
  default; `Ampify.audio.sing.set` takes a `model`, and `ampify sing install` and `status` take `standard` or
  `precise`. Each part of Studio's files is now checked on its own, so a second model downloads only its model.
- Studio's Fourier transforms run about three times faster (a transform of 7680 points made of three of 1280, where
  the generic one went through a slow factor of 15), and Sing checks once a second whether the song is in Dolby
  Atmos, where it read every track's format ten times a second. Sing's own thread now takes about 5 % of one core.
- Apple Music's window thread no longer wakes in a loop while a step of Ampify is under a millisecond away, which
  cost about 1 % of a core with the music paused.
- The tempo the analysis reports is worked out twice a second instead of twenty times, and the Dolby Atmos check no
  longer allocates 64 KB each time it runs.

## 1.5.0 (2026-11-16)

Sing turns the singer's voice down, Apple Music's own lyrics are word by word again, and AutoMix's beat mixes stay on
the beat.

- Sing, in the Marketplace: the singer's voice turned down, as Apple Music Sing does on the iPhone. A microphone
  button in the playback bar opens a switch, a slider for how much of the voice stays, and two qualities. Light takes
  the centre of the stereo image out in the voice's band, at once. Studio separates the voice on the graphics card
  with UVR's MDX-Net Voc_FT model, whose files (about 92 MB) download the first time: the sound is held back 1.3 s and
  Apple's position, lyrics included, is moved back as much, so both stay on what is heard. The music stops for that
  long when Studio starts, after a move in the song and when playback resumes; a pause is silent at once. A song
  playing in Dolby Atmos is switched to its stereo version while Sing is on and back to Dolby Atmos after (Apple Music
  reloads it each time). Elements get the same through `Ampify.audio.sing`, and `ampify sing` installs, checks or
  removes the files.
- Atmos leveler: turning it off and on again kept only the songs measured in between, and forgot every other level.
- AutoMix tells a song playing in Dolby Atmos again: the description of its format ran past what Ampify read.
- Playback guard 1.0.2: leaves a song alone for 10 s after Sing changes, while Apple Music reloads it.
- AutoMix and Sing see a move made with Apple's progress bar: Apple seeks there through a function Ampify did not
  follow.
- Apple Music's own lyrics are word by word again with Ampify on: Ampify asked Apple's player for a lyrics source that
  does not exist, and Apple then kept the line-by-line lyrics for its own panel (#5). Ampify's lyrics, the Song
  panel's karaoke and `player.lyrics()` now get the word times too, from the song's start.
- AutoMix 1.0.2: a mix on the beat takes its speed from the very bars it mixes, and is planned only when every beat
  of one song falls within 25 ms of one of the other's, from Apple's beat grids. Before, the speed came from the
  tempo near the end of one song and the start of the other: over 2,337 mixes planned between chart songs, the beats
  drifted up to 34 ms apart in half of them and past 227 ms in one in ten. A pair that cannot keep together swaps on
  a bar instead.
- Fluent 2.0.4: the lyrics and Up Next panel, which Apple lays over the page, is frosted with the bar's tint, so the
  page no longer reads through the lines.
- Album colors 1.2.3: with a light scheme, the moving background's glass and the wash under an album's header are
  light, so their dark text reads (the page went dark under dark text).
- The Marketplace reads `catalog-1.5.json`, and passes over an element meant for a later Ampify instead of refusing
  the whole catalog: Ampify 1.4.1 would have shown none over Sing's new permission, so it keeps reading a catalog of
  what it can install.
- Play history, a new example app: every song played on this PC once it has played for 10 seconds, newest first and
  grouped by day, stations such as Discovery included, which Apple Music keeps no history for.

## 1.4.1 (2026-11-13)

The accent colour you pick now reaches every button, and the Song panel's lyrics stop catching the wheel by accident.

- The repeat button, the dot under shuffle, Ampify's entry in the sidebar and the Song panel's button take the
  chosen accent, and follow it when it changes, instead of staying in Apple Music's blue.
- The Song panel's lyrics scroll with the wheel only once the pointer has rested on them for a second: before that,
  the wheel scrolls the panel, so passing over the lyrics no longer moves them.
- A setting's slider shows and saves 0.329 instead of 0.32900000000000007.
- The full-screen player's full-screen button really fills the screen, over the taskbar.
- With Lyrics style's blur, word-by-word lyrics light the whole sung line again, not only its last row.

## 1.4.0 (2026-11-13)

AutoMix, steadier lyrics, and an Ampify that does less while nothing changes.

- AutoMix, in the Marketplace: each song flows into the next. It reads Apple's analysis of both songs and mixes on
  the beat when the tempos are close, swaps on a bar or crossfades when they are not. Albums in order, classical music
  and "repeat one" keep Apple's gapless playback, and Dolby Atmos songs are left alone. It is young, and the mixes
  will keep getting better. Extensions can plan their own with `Ampify.automix`.
- Lyrics in the full-screen player no longer settle a line too low before each new line, and the Song panel lights a
  whole line at once, as Apple's own pane does.
- The settings page orders the entries Ampify, its apps and the extensions add to the sidebar, as it already did for
  Apple's entries and the playback bar's buttons.
- Now Playing, Time on hover, the Song panel and AutoMix now come from the Marketplace and update from it, like every
  other element. Now Playing and Time on hover are installed and on at the first start; the copies you have stay.
- Time on hover works with the centred playback bar.
- AutoMix and Time on hover have a picture in the Marketplace.
- Themes and settings are read again only when something changes, instead of every three seconds, and nothing is
  redrawn while Apple Music's window is covered.

## 1.3.4 (2026-11-11)

Lyrics that glide from line to line, a full-screen button in the player, more room for the song on the playback bar,
and your own order for the sidebar and the playback bar's buttons.

- Full-screen lyrics move with Apple's own smooth scroll, the credits no longer overlap the last lines, and the lyrics'
  menu button stays sharp under Lyrics style's blur.
- The full-screen player has a full-screen button next to its close button.
- "Song on the playback bar" (Look tab) gives the song a quarter or a half more of the bar, under every theme.
- An Order group on the Look tab: drag the sidebar's entries or the playback bar's buttons into your own order.
- A theme's `sidebar.json` works again with Apple Music 1.1792.

## 1.3.3 (2026-11-11)

The playback bar's place back in the settings, a finished progress line under the buttons, and a moving background for
every theme.

- The playback bar's place is on the Look tab, under the theme it overrides.
- The moving background is the song's artwork as soft fields of colour drifting behind the pages, under every theme.
- Under the buttons, the progress line shows the elapsed time and the song's length at its ends, as Spotify does.
- With a number of lyrics lines around the sung one, the sung line stands in the middle of the full-screen player.
- A theme can set `"accent": "artwork"`; Artwork uses it, and Cinema puts its progress line under the buttons.
- Ampify's timers stop while Apple Music is minimised, hidden or on another desktop.

## 1.3.2 (2026-11-11)

- The song panel docks again in narrow windows (1.3.1 could leave it over the pages).
- Volume percentage sits next to the volume button (`beside: "volume"` for extension buttons).
- New stable name `.audio-formats`, and Declutter's quality badges setting hides that whole row.

## 1.3.1 (2026-11-10)

- The sidebar that opens under the pointer slides shut instead of snapping.
- A theme's colours reach the song's title and artist in the playback bar.
- Small fixes to the panels' column and to the times above a thick progress line.

## 1.3.0 (2026-11-10)

A new installer, a settings page in tabs, fewer snippets with more settings each, and one place for the playback bar
under every theme.

- Install and updates: an installer and an uninstaller with a window of their own, `ampify uninstall`, update
  offers in a notification, and Marketplace elements that update themselves once a day.
- Settings: five tabs and a search box that finds any setting, each element's settings folded under its name.
- Marketplace: a picture on every card, Install turns the element on, and a Developers tab for the examples.
- Playback bar: one setting places it for every theme, at the top, the bottom or centred under the buttons.
- Themes: Fluent rebuilt on Windows 11's materials, liquid glass for Glass, Apple's mini player themed too, colour
  filters (`filter`, `tint()`, `duotone()`), and the `:checked`, `:selected` and `:disabled` states. Ember joins
  Artwork; High contrast is gone.
- Snippets: merged into fewer, richer ones (Corners, Lyrics style, Progress line, Sidebar style, Declutter, Artwork
  colours), your choices carried over. New: Artwork filters and an equalizer in four shapes.
- Extensions: new Time on hover, A-B loop marks on the progress line, new building blocks (checkbox, progress,
  spinner, divider), a smoother Song panel, and song pages in Listening stats.
- Choose how many lyrics lines show around the sung one in the full-screen player.
- Ampify speaks Italian and Korean too, ten languages in all.

## 1.2.1 (2026-11-07)

The stable release of the 1.2.0 work. Ampify now loads in every build of an Apple Music version it was tested on.

## 1.2.0 (2026-11-07)

A top bar, grouped settings, more of Spicetify's API, and many fixes to the sidebar and the panels.

- Settings: a top bar with Apple's search and a back arrow; settings grouped under headings, with search, reset,
  export and import.
- Reliability: a freeze log, a fix for a stuck library agent (error 9039), skipping proxy detection, IPv4 first
  for songs stuck at 0:00, and warnings about programs known to crash Apple Music.
- Themes: Cosy, Fluent and Ember; a centred playback bar layout; "Follows the artwork" accent; `move-to`,
  `:current` for the sung lyrics line, `@media` for light and dark; new snippets such as Progress mascot, Lyrics
  spotlight and Compact sidebar.
- Extensions: the Song panel, Bookmarks, A-B loop, Copy link; grids, tabs, menus and lyrics nodes; much more of
  Spicetify's API (progress events, mute, clipboard, popups).
- The hover sidebar can be pinned, works on the right (Mirror) and from the keyboard.
- Titles cut with "…" scroll under the pointer, and the full-screen player's cover is sharp on large screens.

## 1.1.1 (2026-11-05)

- Shuffle takes the theme's accent while on, and the progress line reaches a rounded display's corner.
- The full-screen player in a window can be dragged, snaps with Windows' layouts and gives the main window back where
  it was.

## 1.1.0 (2026-11-04)

- Extensions can read and set shuffle, repeat and the volume, add submenus and lit buttons, and be written in
  TypeScript or JSX.
- Themes get `overflow`, `clip-path`, `:playing`, animated backgrounds and names for the lyrics.
- `ampify devtools pick` names the element under the pointer.

## 1.0.0 (2026-11-04)

The first release of Ampify: themes, extensions and a Marketplace for the official Apple Music app on Windows.

- Nine themes and 21 schemes, applied at once, plus snippets to stack on any theme.
- Discord presence, Last.fm scrobbling, a sleep timer, global shortcuts, a skip list, listening stats and new releases.
- Now Playing, an Atmos leveler and a playback guard, shipped with Ampify.
- A Marketplace inside Apple Music, the `ampify` command line, eight languages, and a one-line install without
  administrator rights.
- Nothing is written into Apple Music's package and copy protection is never touched.

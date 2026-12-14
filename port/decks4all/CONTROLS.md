# decks4all — 1.34

One or two decks with WiFi control/library sync. Runs on PortMaster handhelds
and on Windows, macOS and Linux computers (see *On a computer*).

When browsing a shared host library from Deck A or Deck B, highlight a track
and press L2 to open its grid editor. Edits, BPM, first beat, and hot cues are
saved on the host. The handheld receives a temporary waveform preview. The
left stick scrubs, the right stick fine scrubs, A sets the downbeat, and Start
toggles preview on the host. Press B to close the editor. Hold Start with a
hot cue button to set it. Holding the hot cue button for 650 ms deletes it.

By Kim Schultz · @kimschultz.jpg · kimschultz.com.br

## Single Deck

Open BROWSE with START, then press R2 for Settings. Open Layout, choose
Single Deck and return with B. Switching unloads the second deck. Stop it
first. Use Y to load your local track. B selects a silent reference track after analysis. Press START to
switch between the player and browser.

| On the player | Action |
|---|---|
| A / B | Play or pause / cue |
| X / Y | Master Tempo (key lock) / open or close mixer |
| L3 / R3 | Headphone cue (PFL) / sync |
| SELECT + R3 | Reset tempo |
| Left stick left / right | Jog |
| Left stick up / down | FX 1 / FX 2. Push first, then tap SELECT to lock or unlock that slot. |
| Right stick left / right | Decrease / increase tempo |
| Right stick up / down | Raise / lower channel level |
| SELECT + Y | Auto beat loop, press again to exit |
| L2 / R2 | Halve / double the loop |
| SELECT + X | Reloop or exit |
| L1 / R1 | Beat jump back / forward |
| SELECT + L1 / R1 | Halve / double jump size |
| D-pad left / right | Move crossfader |
| D-pad up / down | Zoom waveform |
| SELECT + up / down | Toggle quantize / center crossfader |
| SELECT + left / right | Crossfader fully A / B |
| Hold START + D-pad LEFT / UP / DOWN / RIGHT | Hot cues 1 / 2 / 3 / 4 |
| Hold START + Y / X / B / A | Hot cues 5 / 6 / 7 / 8 |
| START + L1 | Switch A–D / E–H banks |
| SELECT + B | Open or close mixer |
| D-pad in mixer | Left/right select a fader, up/down adjust it |
| START + R1 | Switch the beat master between players |
| START + L2 / R2 | Manual loop in / out |
| START + L3 / R3 | Slip / vinyl jog |
| PERFORM 2/2 | Key shift ±1 semitone, reset, reverse, slip reverse and quantize grid |

For a physical MIDI jog wheel, open Button & MIDI mapping. Choose a jog
wheel row, press X, and turn the wheel. Use 1/127 for two’s complement
relative CC or 65/63 for a wheel centered at 64. Use the Deck A row for
the local player in Single Deck, including on the Deck B handheld.
A wheel nudges during playback and scrubs while paused or in Vinyl mode.

Both titles and covers share the upper left. A stays left, B stays right,
and the filled letter indicates the local player. The key appears below each
title, before the artist. Tap the follower’s header to give it beat master
control. The four equal buttons are MT, SYNC, PFL and BROWSE. Album art comes from
embedded JPEG or PNG pictures (MP3 ID3, FLAC or WAV/AIFF ID3), a same-name
image such as Track.jpg, or a folder cover such as cover.jpg or folder.png.
The record icon marks a missing cover. Paired players share artist names
and 48 × 48 thumbnails with the waveform on your private LAN.

PERFORM has two pages in Single Deck. The second page provides key shift from
-12 to +12 semitones, reverse toggle, momentary slip reverse, jump-size controls
and the cue/loop quantize grid. Key shift is carried in the paired guide.

The upper strip shows the other player at the same time scale. The center
line marks both playheads. In standalone mode B starts a looping visual
reference from its analyzed cue. It makes no sound and uses no second decoder.
In multiplayer, the remote peaks and track title replace this reference.

Hot cues A–H, their loops and ten memory points are saved in the analysis
cache. Store an empty hot cue to set it and trigger it again to play. A memory
call pauses and sets the cue. Slip resumes the underlying beat after a held
hot cue, loop, scratch or reverse. Vinyl changes the jog stick from pitch bend
to scratch. Reverse, delete last hot cue and delete memory are assignable
in Button & MIDI mapping. PERFORM exposes the main controls on touchscreens.

Single and multiplayer use the same profile. In Button & MIDI mapping,
select **Mapping bank** to switch between profiles. Left and right change
the screen whose controls you're editing.
Local transport is mapped to Deck A even on network player B.

## Two handhelds

1. Use the same 1.34 build on both units. Join the same trusted private LAN and select Single Deck Multiplayer
   on both. In Settings → Sync over WiFi choose A on one, B on the other.
2. Match session, mixer sharing and audio routing. Choose CONNECT on both.
   The status should show the peer IP. UDP broadcast and ports 46820 and
   46821 must be available. Session numbers separate groups but provide
   no authentication. Disconnect before changing options.
3. Load separate tracks and wait for analysis. The first playing deck leads.
   A wins a simultaneous start. The follower locks BPM and beat phase within
   its pitch range. Use START + R1, the other track header or the Beat master
   row to transfer control. Pausing or changing tracks on the master passes
   control to the other playing deck. Turn SYNC off to adjust follower tempo. Transport and headphone cue stay local.
   Both Players shares both channels. Own Channel shares crossfader and
   master while each player adjusts their own channel. A Controls Mix
   gives A control of both channels.
4. Audio stays local to each device. Combine the two physical outputs
   externally if you need one master feed. WiFi carries only control, beat
   synchronization, artwork and library metadata.

## DVS, XML and external beats

* In Settings → DVS decoder, select the stereo input, timecode format,
  deck and relative or absolute mode. Select START to enable capture.
  Use a line-level stereo signal from a compatible preamp or player.
  On a Zoom U-24 use inputs 1 and 2 and disable input monitoring.
  Relative mode tracks speed and direction. Absolute also follows the needle.
  Stop decoding to return to internal control. Capture is off at launch.
* Put a rekordbox collection XML export in a browsable folder and open the
  XML as a folder. The app reads available audio files and TrackID playlists,
  the first constant grid and hot and memory cues or loops. Local edits win.
  Mount network music through your OS first. If absolute locations differ,
  preserve paths below Music next to the XML or place tracks beside the XML.
  Use unique filenames for that fallback. Nested playlists are listed flat.
  Private databases, cloud services and live rekordbox sharing are unsupported.
* To listen for external beat broadcasts select Single Deck, then Sync over
  WiFi → Beat source → DJ LINK IN and the player's number (1–6). Connect and
  play an analyzed track on that unit. UDP 50001 must reach this device.
  This mode receives timing only. Select DECKS4ALL again for multiplayer.

## Double screen

Choose Double Deck first, then Layout → Double screen. Single A + Single B
uses the same engine and audio device for both windows. Use SYNC on the
following player after loading. Double + Browser / Grid keeps the decks on
A while B shows the browser or L2 grid editor. START changes input focus
between player and browser. Mixer on screens selects both, A, B or neither.
The grid editor occupies the entire second view while editing. Dual windows
use double-deck gamepad mappings. Handheld support requires two SDL displays.

## Double Deck reference

## Screens
Made for 720x720 (R36 Ultra, RGB30 and alike) -- there it looks exactly as
designed. Other screens get the same layout fitted to them: every row
stretches to the screen's width and the waveforms take the spare height.
Short screens (640x480, 854x480...) are drawn at 600 lines and scaled down a
little; very short ones (480x320 and alike) at 480 lines with slimmer deck
headers, so the text stays sharp; big ones (1080p and up) at 720 lines and
scaled up. The size used is
in `log.txt` (`screen:` line).

## RG40XX V on KNULLI
[PortMaster lists the RG40XX V](https://portmaster.games/installation/supported-handhelds/)
as a 640×480, one-stick handheld supported by KNULLI. This port uses the
same aarch64 PortMaster package as the dual-stick layout. The single-stick
deck-focus walkthrough below assumes **Double Deck**, the default player
mode. **Single Deck** is a separate player mode under Settings > Layout.

1. If needed, install PortMaster from KNULLI: **Start > Device Settings >
   Install PortMaster**. See the [KNULLI PortMaster guide](https://knulli.org/systems/portmaster/).
2. Extract `decks4all-1.34-PortMaster.zip` into `roms/ports/` on the storage
   KNULLI uses for games. Check for both `roms/ports/decks4all.sh` and
   `roms/ports/decks4all/`; there should not be an extra zip-named folder
   around them. Back up `roms/ports/decks4all/data/` and any custom `pad.conf`
   before updating an existing install.
3. Put a few MP3, FLAC or WAV files in `roms/music/`, then launch
   **decks4all** from **Ports**. If the entry is missing, use
   **Start > Game Settings > Update Gamelists** in EmulationStation.

For a first check, load a track on each deck with **Y** and **B**, leave
Browse with **START**, and try the [single-stick controls](#single-stick-layout)
on both decks. Confirm the face buttons by position (Y left, B bottom, X
top, A right), then try Grid Editor and the menu Quit. For a hardware test,
also check stick travel and click, audio with key lock on both decks, and
DSP/FPS and memory with stem tracks. Try USB input if you use it.
`roms/ports/decks4all/log.txt` is overwritten on each launch. It records
PortMaster setup, the detected device and pad mode, and any application
startup errors. With no overrides, the RG40XX V KNULLI launcher should
report `input: sticks=single pad=gc`; that confirms the profile, not that
SDL recognized every physical input.

If decks4all returns to the Ports menu, check that `decks4all.sh` and the
`decks4all/` folder are side by side, then launch once and check
`roms/ports/decks4all/log.txt`. If no file appears, look for `[launcher]`
messages in `system/logs/es_launch_stdout.log` or `es_launch_stderr.log`
on the KNULLI share, if present. `es_script_stdout.log` is for system
hooks and does not contain the port's output.

## Getting started
Opens on BROWSE, in the folder you browsed last (at first: the music
folder). D-pad picks a track, **Y** loads it to deck A, **B** to deck B.
**START** on its own closes / reopens the browser by default.

**Folders:** the browser shows the folder you are in: **UP A FOLDER** first,
then its folders, then its tracks. **D-pad RIGHT** (or Y / B on a folder)
opens a folder, **D-pad LEFT** goes up one. You can go anywhere on the
storage: another SD card, a USB stick, other folders (on Windows, up to
the list of drives).

**Analysis:** new tracks in the folder you are in are analysed (BPM, beat
grid, key, loudness) in the background once — ~10 s each — then cached.
Tempos from 60 to 260 BPM are found (house and techno through hardstyle,
hardcore and frenchcore), whole numbers first. If a folder holds tempos you
know, set **Settings > BPM range for this folder** (e.g. 90 - 180 for D&B,
130 - 260 for hardcore): every track in it — and in its sub-folders — then
lands inside that range. The folder is re-analysed as soon as you leave
Settings. A single track at the wrong octave is fixed in the grid editor
with SELECT + L2 / R2 (÷2 / ×2).

**Sorting:** SELECT + UP / DOWN in BROWSE: file name, title, artist, BPM
(low-high / high-low), key (Camelot), length, not played first.

**Played this set:** a track that has been on the master for 30 s (deck
playing, fader and crossfader open) gets a green tick and its place in the
set (#1, #2, ...). The marks survive a restart; they are dropped when the
app starts more than 8 h after the last one (a new gig), or from Settings.

**Keys** are shown as Camelot and note name: `8A · A min`. A key tag
(Mixed In Key, rekordbox, Traktor) is shown first; Settings > Key shown can
show only the detected key.

## Pad
The tables show the defaults, including the two-stick layout. The RG40XX V
uses the [single-stick layout](#single-stick-layout) by default.

| | Deck A | Deck B |
|---|---|---|
| CUE | **Y** | **B** |
| PLAY / PAUSE | **X** | **A** |
| JOG (stick left/right) | left stick | right stick |
| STICK FX (up / down, springs back) | left stick | right stick |
| SYNC | L1 | R1 |
| LOOP on/off | L2 | R2 |
| BEAT JUMP +16 | L3 (click) | R3 |

Jog: while playing it bends the pitch to nudge; while paused it scrubs, and
pushed fully it fast-searches through the track.

Stick FX: pushing a stick up plays that deck's UP effect, down its DOWN
effect; the push depth is the amount. Defaults: up = HIGH-PASS, down =
LOW-PASS, and both filters go all the way to silence at full push. The stick's
real reach is learned, so a full push is always full effect.

Waveforms are drawn at each deck's tempo: with two synced decks the beat
lines match across the whole screen, not only under the playhead.

D-pad: ◀ ▶ crossfader (hold to slide) · ▲ ▼ waveform zoom.

When shown, the control hints follow the current mappings and the input in
use: keyboard keys after you press a key, and pad buttons after you press
a pad button.

### Single-stick layout
- **Choose a deck:** with the stick centered, press and release **SELECT**
  by itself. The text focus indicator switches between **A** and **B**.
  Focus starts on A and is kept when you return from Browse or Settings.
  There is no time limit for the press. Both decks keep playing; the focus
  only decides which deck gets the stick and its click.
- **Move the stick:** left/right jogs the focused deck and up/down applies
  its FX. Hold **SELECT** before moving for tempo and volume instead. A
  SELECT press used with another button or the stick does not switch focus.
  Center the stick before using it again after changing modes. Moving the
  stick before pressing SELECT still does [FX lock and backspin](#stick--select-tricks);
  FX already locked on the other deck can keep running.
- **Click the stick:** the same click runs the focused deck's **L3** or **R3**
  binding. Defaults: **+16 beats**, **SELECT + click** resets tempo, and
  **START + click** restores all stems. You can remap the two click slots
  separately. Face buttons, shoulders and D-pad don't follow focus.
- **Browse and Grid Editor:** in Browse the stick scrolls the list; in Grid
  Editor it scrubs. Press and release **SELECT** alone in Grid Editor to
  switch coarse/fine scrub; the editor shows the current mode.

To select a layout manually, add `OD2_STICK_LAYOUT=single` or
`OD2_STICK_LAYOUT=dual` to the installed `decks4all/pad.conf` and relaunch.
Use `dual` for two independent sticks; remove the line to use the launcher's
default again.

## Hold SELECT
| | Deck A | Deck B |
|---|---|---|
| KEY LOCK | Y | B |
| HPF LOCK (600 Hz, on/off) | X | A |
| TEMPO (stick left/right) | left stick | right stick |
| VOLUME (stick up/down) | left stick | right stick |
| LOOP x2 / ÷2 | L1 / L2 | R1 / R2 |
| TEMPO to 0 | L3 | R3 |

SELECT + D-pad: ◀ ▶ crossfader hard A / B · ▼ centre · ▲ quantize.
**SELECT + START** is the emergency exit. To exit without a chord,
open **Browse > Settings** and choose **Quit**.

## Hold START: hotcue layer
In every play mode, holding START replaces the lower performance controls with
eight colored hotcue buttons. The colors match the corresponding regions in the
full-track overview. A physical pad or mapped MIDI control lights its on-screen
button while held. The grid editor starts with the same eight button positions;
its bindings can be edited independently.

Stem controls remain available on their mapped MIDI actions or on any buttons
assigned through Settings > Button & MIDI mapping.

## Hold START: stem shortcuts (Double Deck)
| | Deck A | Deck B |
|---|---|---|
| BASS mute / back | L1 | R1 |
| OTHER (instruments) mute / back | L2 | R2 |
| all stems back on | L3 | R3 |

START tapped alone still opens BROWSE (on release). While START is held the
performance buttons show the hotcue layer. The face buttons default to hotcues
in 1.34; you can assign vocals and drums to those buttons again in
**Settings > Button & MIDI mapping**, or map them to MIDI.

## Stems
A track with stems plays as the sum of its four parts -- vocals, drums,
bass, other -- each one muted or brought back on the fly. decks4all doesn't
split tracks itself (a handheld is far too slow for that): split them on a
computer with Demucs, Ultimate Vocal Remover, Logic, FL Studio and alike,
then put the stems next to the track, either way:

```
music/
  Track.mp3
  Track.stems/           a folder named after the track
    vocals.wav  drums.wav  bass.wav  other.wav
```
or files next to the track: `Track (Vocals).wav`, `Track - Drums.flac`,
`Track_bass.mp3` ... Names understood: vocals / vocal / vox / acapella,
drums / drum / percussion, bass, other / instrumental / inst / melody.
Two stems are enough (e.g. vocals + instrumental). WAV, FLAC or MP3.

- The browser hides the stem files and marks the track **STEMS**.
- Stems are lined up with the track by themselves (a split that starts a
  bit early or late is fine). Stems that don't match the track are not used
  (**STEMS DON'T MATCH** on the deck) and the track plays normally.
- On a stem deck the waveform shows four lanes (VOC, DRM, BAS, INS; a muted
  lane goes grey) and the mixer shows four stem faders where the EQ was. The
  EQ keeps working from MIDI or a mapped button.
- **Memory:** stems take four times a track's memory: about 42 MB per
  minute of music (a 7-minute track = ~300 MB, so two 7-minute stem tracks
  fit at once). decks4all keeps all
  decoded audio under 700 MB and leaves room for the system; if a track's
  stems don't fit it plays the normal track and the deck says
  **STEMS: NO MEMORY**. Settings > Stems shows what is in use.

## Stick + SELECT tricks
Push a deck's stick first, then press SELECT:

- **FX lock** -- stick up or down (an FX playing) + SELECT: that FX stays at
  that amount after you let go of the stick (the deck shows **UP LOCK** or
  **DN LOCK**). The two directions are independent: with the down FX locked
  the stick still plays the up FX, and the other way round -- you can lock
  both. To unlock one, push the stick that way again and press SELECT.
- **Backspin** -- stick at least 75 % left or right + SELECT: the deck spins
  backwards like a flicked record, slows down and stops (about 1.4 s); press
  PLAY to start it again.

After a trick that stick does nothing until it is back in the centre, so the
SELECT layer's tempo / volume don't move by accident.

## Settings (from BROWSE, press R2)
A scrolling list: **Skin**, **Colours**, **Waveform colours** and **Background** (see below), frame rate (60 / 30),
HPF lock frequency (300–1500 Hz, default 600), master gain (manual, -12 to
+6 dB), key lock on new decks, pitch range (±6 / ±10 / ±16 / WIDE ±100 %),
quantize, DSP/FPS readout, default waveform zoom, crossfader curve, and the
four stick FX: **Deck A stick UP / DOWN, Deck B stick UP / DOWN**,
**Play button quantization**, **Gain & loudness** (a page of its own, see
below), **Played-track marks** (RIGHT clears them), **Key shown**, **BPM range
for this folder** (AUTO, or one octave from 60 - 120 up to 130 - 260 BPM:
track analysis puts every BPM inside it),
**Stems** and **Layout** (pages of their own, see below), two submenus:
**Button & MIDI mapping** and **Audio routing & headphone cue**, and **Credits** (author and libraries). D-pad
up/down chooses, left/right changes (live), B or R2 goes back and saves to
`data/settings.conf`.

### Skin, colours, waveform colours
Three separate choices:
- **Skin** -- the drawing style: **REGULAR** (flat), **DESKTOP 95** (grey 3D
  windows on a desk), **FRUTIGER AERO** (glossy glass, sky and bubbles).
- **Colours** -- each skin has its own palettes:
  REGULAR: CLASSIC, NEON, DAYLIGHT, CANDY, RETRO, BOOTH, SAKURA ·
  DESKTOP 95: TEAL, PLUM, SLATE, NEON, CANDY ·
  FRUTIGER AERO: SKY, OCEAN, MEADOW, NEON NIGHT, CANDY BUBBLE.
  Switching skin keeps NEON or CANDY when the new skin has one.
- **Waveform colours** -- MATCH THE COLOURS (the palette's own), BLUE / AMBER /
  WHITE, NEON, CANDY, RGB, OCEAN, SUNSET, FIRE & ICE. Always three clearly
  different colours for low / mid / high; on a light background they are
  darkened (white turns into the text colour) so they stay readable.

- **Background** (shows on FRUTIGER AERO) -- GRADIENT (plain), BUBBLES (1.1's
  look), PILLS, BEACH (a lagoon with a palm and a lens flare), UNDERWATER
  (a bright reef: dolphin, tropical fish, glass bubbles), SMILEY (a glossy
  smiley in sunglasses on a green hill). These three take on the palette's
  mood (NEON NIGHT makes them a night scene), and text on them gets a soft
  glow so it stays readable. Painted once,
  then free: no extra work per frame, and they never move, so the screen
  still idles down to save battery.

Your 1.1 skin carries over: SKY GLASS is now FRUTIGER AERO · SKY and DESKTOP
95 is DESKTOP 95 · TEAL.

### Stick FX (all light on the CPU)
- **LOW-PASS / HIGH-PASS** 24 dB/oct sweep; the last part of the push fades to silence.
- **ECHO** ping-pong repeats at 1/2, 1/4, 1/8 or 1/16 of a beat (deeper push =
  shorter), locked to that deck's BPM; repeats ring out after you let go, keeping
  the division you chose.
- **REVERB** small room-to-hall wash; also rings out after you let go.
- **ROLL** loops a beat slice from the next grid line (1/2, 1/4, 1/8, 1/16 beat
  as you push deeper); the track keeps running underneath and comes back in time.
- **GATE** tempo-synced chop, same divisions as ROLL, deeper push = harder chop.
- **CRUSH** bit depth and sample-rate reduction.
- **FLANGER** slow sweep over 8 beats.
- **NOISE** a white-noise riser laid over the track.
- **OFF** that direction does nothing.

### Crossfader curves
- **SMOOTH** equal power: constant loudness all the way across (default).
- **BLEND** straight linear fade, a gentle dip in the middle.
- **FULL** dipless: both decks stay at full until the centre, for long blends.
- **SLOPE** both full over the outer thirds, the whole change in the middle third.
- **CUT** scratch: the other deck opens in the last 4 % of travel.

Every curve is rounded at its corners and the fader is smoothed (~12 ms) and
ramped per sample, so even an instant D-pad slam never clicks. The tempo
stick moves through the same share of the fader at every pitch range, so
±6 % is finer, like a CDJ.

## Gain & loudness (Settings > Gain & loudness)
- **Deck auto-gain** (ON): every track gets a fixed gain from its measured
  loudness (ITU BS.1770 LUFS) to the **target** (-14 LUFS). It measures the
  **loudest 30 %** of the track by default (or 50 / 20 / 10 %, or the whole
  track): the drops and choruses, not the peaks. Loud masters are turned
  down (up to the **max cut**, -18 dB); quiet ones are lifted at most the
  **max boost** (+3 dB) and never past their own peak. Nothing is measured
  live, so the level cannot pump. If a measurement arrives while the deck
  is playing, it **glides** at 3 dB/s (or waits until the deck stops).
- **Manual deck GAIN** (±12 dB): pad buttons or a MIDI knob (map them in
  Button & MIDI mapping; nothing is mapped by default). It is **remembered
  per track** (or back to 0 dB on load, or stays on the deck). The GAIN
  meter next to the EQ shows the total; its white tick is the auto part.
- **Master auto-gain** (ON): a slow leveler on the summed decks, to -14 LUFS,
  between -6 and +2 dB, 0.15 dB/s. It only lifts on full-level music (never
  a breakdown or silence) and ignores changes under 1 dB.
- **Master gain (manual)**, -12 to +6 dB, and where the soft **limiter**
  starts (-1 / -2 / -3 / -6 dBFS; it never clips).
- The bottom of the page shows each deck's loudness and gains, and the
  master's, live. The deck screen shows MASTER and AUTO under the crossfader.

## Stems (Settings > Stems)
- **Load stems when a track has them** -- ON / OFF (off: tracks play as
  usual and use a quarter of the memory).
- **Stem mute fade** -- how fast a stem goes out and back in: QUICK (15 ms,
  no click), 1/4 BEAT, 1/2 BEAT, 1 BEAT, 2 BEATS (at the deck's tempo).
- **Stem mutes on a new track** -- ALL STEMS BACK ON, or STAY AS THEY WERE.

## Layout (Settings > Layout)
Choose what the deck screen shows, or adjust the accessibility and stick
settings below those rows. Hidden deck controls keep working from the pad
and MIDI.
- **Stem faders** (in place of the EQ on a stem deck) -- SHOWN / HIDDEN.
- **EQ bars (HI / MID / LOW)** -- SHOWN / HIDDEN.
- **Hint lines at the bottom (cheat sheet)** -- SHOWN / HIDDEN: hidden, the
  waveforms get the room.
- **Stem lanes in the waveform** -- SHOWN / HIDDEN (hidden: the usual
  3-colour waveform on a stem deck too).

## Button & MIDI mapping (Settings > Button & MIDI mapping)
Bindings are per action and per screen: **Decks**, **Browse**,
**Settings** (including its pages) and **Grid Editor**. Pad and keyboard
bindings can be set independently: changing a key does not change the pad
binding. Until an action's key is explicitly assigned or cleared, it follows
the current pad layout using the legacy keyboard keys.
Focus, layer activation, Browse and editor scrub mode can be mapped along
with other actions. The same input can do different things in different
screens or layers.

For button learn, choose the action, input device and layer before
capturing the new button or key. There is no capture countdown and no need
to hold a modifier to select a layer. Review the proposed binding and any
conflict before confirming, or cancel to keep the current binding. The app
keeps a working route to Browse, Settings and Mapping and protects the
controls needed to back out or confirm.

The deck MIDI controls still use note/CC learn. A MIDI pad or key usually
sends a note; a knob or fader usually sends a CC. A CC can also be used as
a button (pressed above half). Alternatives to the stick include MIDI
tempo and channel-volume faders, stick-FX amount (centre = off) and beat
jump. For jog, map a relative MIDI encoder using the protocol your controller
sends (**+1 / 127** or **65 / 63**), or assign digital jog to a pad or
keyboard button. USB MIDI devices the operating system exposes can be mapped
after connecting.

Double Deck uses `data/mapping.conf` on the handheld; Single Deck and
Single Deck Multiplayer use `data/mapping-single.conf` (see
[On a computer](#on-a-computer-windows-macos-linux) for desktop paths).
Existing pad and MIDI records still load; 1.1 files get START-layer stem
defaults where those buttons are free. New screen, keyboard and axis
records are saved alongside the original bindings. Back up the file before
resetting the profile or opening it with an older version.

### Playing without simultaneous presses
In **Settings > Layout**, the default layer mode is **hold**. Choose **one-shot** to press and
release a layer control, then press one action; the layer clears after
that action. Choose **latched** to leave that layer active for several
actions until you cancel it. Use the layer indicator to check which
bindings are active. For a no-chord layout, keep separate bindings for
entering a layer, switching stick focus and opening Browse. If you repurpose
a button used by a default shortcut, give that shortcut a new binding if
you still need it. Keep working navigation, select and back bindings.

For a starting point, back up `data/mapping.conf` and copy
`examples/chord-free.mapping.conf` to `data/mapping.conf` while the app is closed.
It replaces the active mapping until you restore your backup. Choose
**One-shot** in Layout. On Decks, **D-pad Up** switches focus, **Down** arms
the START layer, **SELECT** arms the SELECT layer, and **START** opens
Browse. After arming the START layer, **Y** mutes Deck A vocals instead of
triggering hotcue 5. In the editor, **X** switches coarse/fine and **L1/R1**
seek by that step. This example trades the main deck zoom buttons and some
SELECT shortcuts for button-only jog, tempo, volume and FX.

For a practice run: load both decks from Browse, switch stick focus with
its own action, activate the START layer and press a stem control, then
cancel the layer (if latched). Open Browse with its own action, open Grid
Editor and make an edit. Return to Browse to save, then open Settings >
Button & MIDI mapping, learn a binding and exit using Settings > Quit.
Each step can be done with separate presses.

### Playing without a stick
In the mapping screen, assign digital jog and tempo, volume and FX steps
for Decks, and coarse/fine seek for Grid Editor. Those extra digital
actions start unbound in the legacy layout, so assign the ones you need to
pad buttons or keyboard keys first. Browse and Settings already support
digital navigation. **Settings > Layout** can disable stick movement, swap
its axes, invert a direction or adjust the deadzone. If you prefer to set
these at launch, use `OD2_STICK_SWAP_AXES=1` in `pad.conf` to swap
horizontal/vertical roles, `OD2_INVERT_LX=1` or `OD2_INVERT_LY=1` to flip a
direction, `OD2_DEADZONE` to tune drift, and `OD2_STICK_DISABLED=1` to play
without analog input. Disabling analog leaves the stick click available.
If you also use a desktop build, the equivalent optional lines in
`mapping.conf` are `axis swap 1`, `axis invert_x 1`, `axis invert_y 1`,
`axis deadzone 14` (percent), and `axis enabled 0`. The launcher overrides
take precedence when set.

Use the optional readability controls if small text or fast repeats are
an obstacle: larger/higher-contrast navigation and hint text, longer
notifications, and slower or disabled navigation repeat. Focus, grid
scrub mode and layer state are shown in text, not just by colour.

## 3-band EQ (for DJ controllers)
Each deck has a HI / MID / LOW isolator EQ, like a club mixer channel. On the
deck screen each side of the mixer shows, from the screen edge inwards:
**VOL** (channel fader), the level meter, then **HI MID LOW** (same order on
both sides).

- The white line is 0 dB. A bar going up is a boost (up to +6 dB), going down
  is a cut. A killed band shows an empty bar with a red cap and red label.
- Bands split at 250 Hz and 2.5 kHz. A full cut or kill takes the band out
  completely (about -30 to -40 dB), and the three bands add back up flat.
- MIDI knob: fully left = kill, centre = 0 dB (snaps to centre), fully right
  = +6 dB. Changes glide over a few ms, so fast twists and kill taps don't click.
- **Not on the gamepad by default** -- the playing buttons stay as they are.
  Map them in Settings > Button & MIDI mapping: per deck *EQ HI / MID / LOW
  kill* and *EQ reset (flat)* (buttons or MIDI pads), and *EQ HI / MID / LOW
  (MIDI knob)*.
- While all three bands sit at 0 dB the EQ is switched out and costs no CPU;
  the sound is exactly the same as without it.

## Audio routing & headphone cue (Settings > Audio routing & headphone cue)
- **Output mode**
  - **STEREO MASTER** -- one output, as before.
  - **SPLIT CUE** -- one jack + a stereo-to-two-mono splitter: left = master
    (speakers), right = headphones.
  - **4-CHANNEL INTERFACE** -- a USB DJ interface on the OTG port: outputs
    1-2 master, 3-4 headphones.
  - **TWO DEVICES** -- master on one output, headphones on another (e.g. the
    jack and a USB DAC).
- **Master output / Headphone cue output** -- system default, or any output
  the system sees: built-in, USB DAC or DJ interface on the OTG port, ...
  Changes apply at once. If the chosen device is unplugged, sound falls back
  to what is there; plug it back and it is picked up again.
- **Deck A / Deck B headphone cue** -- which decks you hear in the headphones
  (after the stick FX, before the channel fader). Also mappable to buttons.
- **Headphone cue / master mix** -- what you hear while a deck cue is on
  (cue only ... master only), **Headphone level**, **Master channel**
  (stereo / mono).
- **Master in headphones when no cue** (default **ON**, for the three
  two-output modes) -- with no deck cue pressed the headphones play the
  master; press either deck's cue and they switch to cue listening (one or
  both decks); release both and the master comes back. The switch glides over
  20 ms, so it never clicks. **OFF**: the headphones stay silent until you cue.

A deck in the headphones shows **HP CUE**. The bottom of the page shows the
device that is actually in use and what the headphones are hearing right now
(and `log.txt` has it too).

## Grid editor (from BROWSE, press L2)
Fixes the beat grid of **one track** (the selected one) — the automatic
analysis is good, but like on any DJ software some tracks come out with the
beat missed or the bar count off. The track plays on its own with a click on
every grid beat (high click = bar start).

| | |
|--|--|
| START | play / pause |
| Hold START + D-pad LEFT / UP / DOWN / RIGHT | Set hot cues 1 / 2 / 3 / 4 at the playhead |
| Hold START + Y / X / B / A | Set hot cues 5 / 6 / 7 / 8 at the playhead |
| Hold START + a hotcue button | Hold for 650 ms to delete that hot cue |
| Hold START + L3 twice | Confirm **CLEAR ALL** and delete every hot cue |
| Left stick / right stick | scrub (fast / fine) on dual-stick; SELECT alone toggles coarse / fine on single-stick |
| L1 / R1 | back / forward 1 bar · L2 / R2: 16 bars |
| **Y** | **beat on the playhead**: the nearest grid line moves exactly onto the playhead (BPM and bar count stay) |
| **A** | **beat 1 here**: the grid line nearest the playhead becomes the start of a bar |
| D-pad LEFT / RIGHT | move the whole grid 1 ms earlier / later (hold: faster) |
| D-pad UP / DOWN | BPM +/- 0.01. Hold: fine-tunes in 0.01 steps (~0.25 BPM a second) for 3 s, then runs through whole BPM numbers (~10 a second, landing on round values). The beat marked PIVOT stays put |
| X | metronome on / off |
| B | back to the browser |
| SELECT + Y | snap the grid onto the kicks (finds them over 32 beats; says so if it can't) |
| SELECT + A | round the BPM (127.98 -> 128) |
| SELECT + L2 / R2 | BPM ÷2 / ×2 |
| SELECT + UP / DOWN | zoom |
| SELECT + B | undo every change since you opened the track |
| SELECT + X | back to the automatic grid |

The grid-editor START action is tap-sensitive. A tap starts or pauses the
preview. Holding START exposes the hotcue layer. The hotcue positions are saved
with the track. To arm the layer without a timed hold, map **Activate START
layer** to a separate button or key in the **Grid Editor** mapping context and
use **One-shot** or **Latched** in Layout.

Typical fix: zoom in, put the playhead on a kick, **Y**; put it on a bar
start, **A**; then check the three DRIFT CHECK windows (early, middle and late
in the track) and nudge **UP / DOWN** until the lines sit on the kicks in all
three. Edits are saved by themselves for that track only (a small `.grid`
file beside the analysis cache), work at once on a deck holding the track,
and survive re-analysis. Edited tracks show **GRID** in the browser.

### Play button quantization
- **NOT QUANTIZED** (default): PLAY starts at once, as before; SYNC then pulls
  the deck into phase.
- **QUANTIZED (with SYNC)**: on a deck with SYNC on, PLAY arms the deck
  (**WAIT BEAT** blinks) and it starts on the exact sample where the other
  deck's beat lines up with it -- already in phase. Press PLAY again to cancel.
  With SYNC off, or the other deck stopped, PLAY starts at once.

## CDJ behaviour
- CUE while playing: back to the cue point and stop.
- CUE while stopped somewhere new: sets the cue there (snapped to the beat).
- Hold CUE: plays from the cue until you let go. Press PLAY while holding to keep going.
- SYNC matches tempo and locks the beat phase; moving that deck's tempo turns it off.
- A deck that is playing will not accept a new track (pause it first).
- HPF LOCK is a fixed high-pass latched on top of the stick FX; it fades
  in and out over 15 ms, so you can punch it on the beat without clicks.

## On a computer (Windows, macOS, Linux)
- **Window:** it opens as a 720x720 window. Resize it as you like, and
  press **F11** for fullscreen. `--size 1280x720` picks the layout shape.
- **Music:** comes from your Music folder. Drop another folder (or a track
  in it) onto the window to switch, and the app remembers it. You can also
  start it with the folder as the argument.
- **Gamepad:** any standard pad (Xbox, PlayStation, most USB pads). Buttons
  work by position, like the handheld: right = **A**, bottom = **B**,
  top = **X**, left = **Y**, Back / View / Share = **SELECT**.
  The triggers are L2 / R2.
- **Keyboard:**

  | Key | Button | Key | Button |
  |--|--|--|--|
  | L | A | Q / W | L1 / L2 |
  | K | B | O / P | R1 / R2 |
  | S | X | Z / M | L3 / R3 |
  | A | Y | arrows | D-pad |
  | Enter | START | Left Shift | SELECT |
  | F11 | fullscreen | Esc | quit |

  For keyboard-only use, assign digital jog, tempo, volume, FX and grid
  seek in [Button & MIDI mapping](#button--midi-mapping-settings--button--midi-mapping).
- **MIDI controllers:** plug one in, then map it in Settings > Button & MIDI
  mapping (MIDI learn).
- **Where settings live:** settings, mapping, the analysis cache and
  `log.txt` are in `%APPDATA%\decks4all` (Windows),
  `~/Library/Application Support/decks4all` (macOS) or
  `~/.local/share/decks4all` (Linux).

## Performance notes
When nothing plays and nothing is touched for 2 s the screen drops to ~15
fps, and after 3 more quiet seconds to ~4 fps. Any button wakes it
instantly. The handheld stays cool, so it doesn't throttle when it
matters. (With a MIDI controller connected it stays at ~15 fps, so knobs
answer at once.) All text is drawn in one GPU batch, and the key
lock search runs on NEON (about half the audio CPU of 0.2).

## If something is wrong
Found a bug? Please tell me on Instagram, **@kimschultz.jpg**. I'd love to
hear about it. Say what you were doing and, if you can, send the `log.txt`
from this folder. Thank you!

`log.txt` next to this file has everything: audio driver and rate, pad
name, analysis results, `[mem]` and `status` lines every 15 s.

**Custom bindings make it hard to get back into Mapping?** Add
`OD2_SAFE_BINDINGS=1` to the installed `decks4all/pad.conf` and relaunch,
or set the environment variable when starting the desktop executable.
This launch uses defaults without overwriting `mapping.conf`. Remove the
override and relaunch to use your saved profile again. To reset outside the
app, close it and move `mapping.conf` aside; the next launch uses defaults.

**Physical buttons feel swapped even with default bindings?** Device
calibration is separate from remapping actions. Check the pad mode in
`log.txt`. In `pad.conf`, `OD2_PAD=gc` selects SDL GameController mode (the
RG40XX V KNULLI profile's default); `OD2_PAD=native` selects raw joystick
input. For native calibration,
set `OD2_PAD_DEBUG=1`, press the buttons and use the raw indices shown on
screen to adjust the corresponding `OD2_BTN_*` lines. Remove the debug
setting when done. Neither pad mode selects the stick layout.

Credits and licences: Settings > Credits. SDL2 (zlib licence), dr_libs
(public domain / MIT-0), stb_truetype and stb_image_write (public domain /
MIT), Barlow Condensed font (SIL Open Font License).

<div align="center">

# JTrace

An eight-voice MPE oscilloscope synth: every patch is animated wireframe line art, drawn by the left
channel as X and the right as Y, for a real XY scope.

[![CI](https://github.com/jeffmhopkins/Jclap/actions/workflows/build.yml/badge.svg)](https://github.com/jeffmhopkins/Jclap/actions/workflows/build.yml) [![C++: 17](https://img.shields.io/badge/C%2B%2B-17-blue)](../../CMakeLists.txt) [![CLAP: 1.2.10 instrument](https://img.shields.io/badge/CLAP%201.2.10-instrument-blue)](https://github.com/free-audio/clap) [![voices: 8](https://img.shields.io/badge/voices-8-blue)](#notes-and-the-beam) [![MPE: yes](https://img.shields.io/badge/MPE-yes-blue)](#mpe) [![MCP: presets](https://img.shields.io/badge/MCP-presets-blue)](#making-presets-with-an-agent-mcp) [![GUI: Visage](https://img.shields.io/badge/GUI-Visage-blue)](https://github.com/VitalAudio/visage) [![License: MIT](https://img.shields.io/badge/license-MIT-blue)](../../LICENSE)

</div>

Version 0.1.0. Plug the output into an oscilloscope in XY mode (left to X, right to Y) and play: each
note draws its own picture, and the note's pitch is how fast the beam goes round it, so you hear the
picture too. The panel has its own scope, which glows like a CRT's phosphor, but the plugin is made
for the real thing first.

![Panel](docs/panel.png)

## Pictures

SHAPE picks the picture. Nothing in it is still: every figure drifts, breathes and rocks on its own,
each note's copy a little differently.

- **Flat**: Polygons, Stars, Roses, Lissajous, Spirograph and Spiral. Each is a run of frames that
  morph into one another (a triangle to a square to a pentagon...).
- **Solids**: Cube, Tetrahedron, Octahedron, Icosahedron, Torus Knot, Globe and Hypercube, wireframes
  turning in depth (the hypercube rotating through the fourth dimension).
- **Scenes**: Christmas, a simple line drawing made for a scope: a cottage with its door open and a
  wreath under the gable, lights swagged along the roof, a big tree with a star, garlands and
  baubles, a wrapped present beneath it, stockings hung over the fire, a snowman in the snow, falling
  flakes, and Santa's sleigh and reindeer crossing the crescent moon. The camera drifts through it on
  a one-minute loop: from the fire back across the room and out through the door, up to see the house
  under the moon, round the garden and back in. A scene has eight layers (House, Tree, Fireplace, Presents,
  Lights, Outdoors, Snow and Sky), all seen through the same moving camera. With Share or Sum **each
  note draws one**, so more notes fill the scene in; with Mono the whole scene is always drawn. The
  house is solid, though drawn in wire: its walls and roof hide what's behind them, so from outside
  you see into the room only through the doorway. Every layer is one or two long strokes, each
  starting near where the last ended, so a whole view is a few bold lines with few jumps, enough to
  read clearly in the 250 to 370 samples a low melody note has for it.
- **Tools**: Calibrate, a still test picture for setting up a scope (see [On a real scope](#on-a-real-scope)).

The PICTURE controls:

| Control | Range | Does |
|---|---|---|
| ANIMATE | Morph, Step, Freeze | How the picture moves through its frames: gliding, jumping, or held |
| RATE | 0.05 to 20 Hz | Frames a second |
| MOTION | 0 to 400% | How fast each part moves on its own: turning, swinging, falling snow, and a scene's camera |
| SPIN | ±2 turns/s | Extra turns about the vertical (in a scene, the camera looks round) |
| ROLL | ±2 turns/s | Extra turns about the screen's centre |
| RESTART | Free, Note | Free: every note follows one running clock. Note: each note's picture starts from the beginning |
| PICK | Order, Key | Which scene layer a note draws: the next one free, or by key (C, C#, D... each pick a layer) |

## Notes and the beam

Eight voices. The note's pitch sets how many times a second its picture is traced: A3 (220 Hz) draws
its picture 220 times a second, in 218 samples at 48 kHz. A lower note has more samples, so it draws
finer; a higher one is coarser but steadier. OCTAVE and TUNE shift every note.

| Control | Range | Does |
|---|---|---|
| POLY | Share, Sum, Mono | **Share**: notes take turns on the beam, so each draws its own picture on the scope (and the sound is a buzz of all of them). **Sum**: they add, for the classic oscilloscope-music sound (on a scope, a blend of the pictures). **Mono**: the newest note is the pitch, and each of its traces draws the whole picture (a scene's every part; with figures, every held note's copy), so the tune is the one pitch heard (see [Melody and Mono](#melody-and-mono)) |
| SIZE | 0 to 100% | How big the picture is |
| DRAW | 5 to 100% | How much of each trace is drawn |
| SPREAD | 0 to 100% | How far apart each note's copy of a figure sits, on a ring round the centre (not for scenes) |
| PERSP | 0 to 100% | Depth for the solids: near is bigger |
| FOCUS | 300 Hz to Off | Softens the beam (and the sound): rounds corners and jumps |
| SLICE | 0.5 to 20 ms | With Share, how long each note keeps the beam before the next. It always finishes the trace it's on, so each note's picture is whole |

The beam moves at the same speed along every line, so a picture is evenly bright, and it jumps
between strokes (and over anything out of sight) without spending time on the way.

## Melody and Mono

On an XY scope the sound *is* the picture: the pitch you hear is how many times a second the
waveform repeats. With Share, the beam hops between the notes' pictures every few milliseconds, so
no note repeats for long, and what you hear is mostly a low buzz at the rate it hops. Mono fixes
that: one trace at the melody note's pitch draws the whole picture, so the output repeats exactly at
that pitch. In a scene, Mono always draws the whole scene, so nothing comes and goes as the notes
change. The trade is detail: a trace has 48,000 ÷ pitch samples at 48 kHz (about 180 for C4, 370 for
C3) for everything on screen, so higher notes draw a coarser picture; Christmas Carol, the scene in
Mono, plays an octave down for that reason. Each sample is the beam's average over the stretch of
path it covers rather than a point on it, so a fast trace rounds its corners the same way every time
round instead of shimmering.

## Per-note outputs

Besides the main pair, JTrace has eight more stereo outputs, **Note 1** to **Note 8** (X left, Y
right). Output N is the N-th sounding note (by its place, the order notes took) drawing the whole
picture (a whole scene, or every held note's figure) at its **own** pitch, the way Mono does for the
newest note. So
each output is one clean note with the full scene, and any one of them can go to a scope. In a host
that supports multiple outputs (Bitwig: the device's chain/outputs), route the ones you want.

## Envelope

An ADSR per note (ATTACK, DECAY, SUSTAIN, RELEASE), drawn with a dot for every sounding note. It sets
each figure's size, so a picture grows in and shrinks away. A scene's parts are pieces of one world,
so they don't grow or shrink: a part is there while its note sounds. **ENV>DRAW** turns it into how much is
drawn instead: at 100% the picture sketches itself in as the note starts and unwinds as it ends.

## Output

| Control | Range | Does |
|---|---|---|
| LEVEL | −60 to 0 dB | The whole picture's size on a scope |
| VELOCITY | 0 to 100% | How much velocity sets each note's size |
| PRESSURE | 0 to 100% | How much MPE pressure grows the note's picture |
| TIMBRE | 0 to 100% | How far MPE timbre moves through the frames |
| OCTAVE, TUNE | ±3 oct, ±12 st | Every note's pitch, so how fast it traces |
| BEND | 1 to 96 st | The MPE bend range |

## On a real scope

JTrace's output is the picture, so nothing should change it on the way: no effects after the plugin,
the track fader at 0 dB, no limiter on the master, and the sample rate at 48 kHz (it works at any
rate; the notes below assume 48 kHz). The scope goes in XY mode, left channel to X, right to Y. It is
made for an analog scope, and the SCOPE OUT row is for setting one up.

| Control | Range | Does |
|---|---|---|
| COUPLING | DC, AC | **DC**: X and Y go out exactly as drawn, for a DC-coupled interface (one made for CV, or a scope on DC input). **AC**: the picture is kept centred, as a 3 Hz high pass, which is what most audio interfaces (AC-coupled) do anyway. Use AC unless your interface passes DC, so the picture doesn't drift as it changes |
| FLIP X, FLIP Y | Off, On | Mirror the picture, for a channel that comes out inverted |
| SWAP | Off, On | Swap X and Y, for leads the other way round |
| BLANK | 0 to 8 samples | How long the beam takes to cross each jump between strokes |

**Setting up.** Load the **Calibrate** preset and hold a note. You should see a square right to the
edges, a circle inside it, a cross through the centre and a small tick in the **top-right** corner.
If the tick is somewhere else, use FLIP X, FLIP Y or SWAP until it's top right. Then set the scope's
gain so the square just fills the screen.

**What an analog scope shows.** A CRT shows a line as bright as the beam is slow over it.

- *Even brightness.* The beam moves at a constant speed along every line, so the whole picture is even.
- *Jumps.* Without Z-axis blanking, the beam stays lit when it jumps between strokes, so every jump leaves a faint line and a little dot where it lands. JTrace keeps jumps few and short: each figure's strokes are ordered so that each jump is to the nearest stroke. With BLANK at 0 a jump takes one sample, which keeps its line faintest. 1 or 2 samples soften the ringing where it lands, at the cost of a slightly brighter jump line.
- *Flicker.* A phosphor fades in a few milliseconds, so each picture has to be redrawn about 40 times a second or more to look steady. With Share, notes take turns, so each note's picture is redrawn less often the more notes there are. At 48 kHz, all the notes together get about 1,200 samples per redraw at 40 Hz. Under the scope-out controls, the panel shows the fewest samples any note has for a trace, the jumps per trace, and how many times a second each picture is redrawn, marked "(flickers)" below 40 Hz. To steady a picture, play fewer notes or higher ones, or use a shorter SLICE.
- *The resting dot.* With no notes, the beam sits still in the centre. Turn the intensity down when nothing is playing, so the dot doesn't burn the screen.

Oversampling wouldn't sharpen the picture: the interface's own reconstruction filter decides how a
jump or a corner rings, whatever the plugin's rate. FOCUS (a gentle low pass) and BLANK are the tools
for that.

## Presets

20 factory presets plus Calibrate, in five groups: Init, **Flat** (Shape Shifter, Starburst, Rose
Garden, Lissajous Lab, Spirograph, Sketch Pad, Soft Focus), **Solids** (Spinning Cubes, Pyramid
Pluck, Octa Drone, Icosa Glass, Knot Theory, Globe Trotter, Tesseract, Wire Chorus), **Scenes**
(Christmas Scene, Christmas Keys, where each key picks its layer, Christmas Carol, in Mono for
playing a tune, and Drawn In Snow, where the scene sketches itself in) and **Tools** (Calibrate). Your own are saved from the preset bar as `.jtpreset`
files in the JTrace preset folder.

## Making presets with an agent (MCP)

`jtrace-mcp` is a small [MCP](https://modelcontextprotocol.io) server (stdio) that lets an AI agent
make JTrace presets: it reads and writes the same preset folder the plugin uses, and can render a
preset to a picture of the scope so the agent sees what it made. Build it with the plugin
(`cmake --build build --target jtrace-mcp`), then add it to Claude Code:

```
claude mcp add jtrace -- /path/to/build/plugins/jtrace/jtrace-mcp
```

| Tool | Does |
|---|---|
| `describe` | Every param with its range, default and units, and the shapes, choices and preset groups |
| `list_presets` | The factory and user presets |
| `get_preset` | One preset's values, by name |
| `save_preset` | Saves a user preset: a base preset, then values by param name, as numbers or display text ("440 ms", "Cube") |
| `delete_preset` | Removes a user preset |
| `preview` | Plays a preset (or unsaved values) offline with some notes and returns the scope picture as a PNG |

Set `JTRACE_PRESET_DIR` to point it at another folder. A preset the server saves shows in the
plugin's preset menu the next time the menu opens.

## MPE

Every note bends, presses and slides on its own: bend moves its pitch (so its trace rate), pressure
grows its picture (PRESSURE) and timbre (CC 74) moves it through the frames (TIMBRE).

## Automation and modulation

Every parameter is a host parameter. The picture, beam, envelope and output knobs can be modulated
per voice, so a polyphonic modulator moves each note's picture on its own; the choices (SHAPE,
ANIMATE, POLY...) and the SCOPE OUT controls are global.

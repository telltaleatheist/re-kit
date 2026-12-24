# CD audio from a disc image

`rekit/cue_audio.h` writes each AUDIO track of a cue sheet as `trackNN.wav`: 44100 Hz, 16-bit, stereo, copied from the
image. A WAV's samples have the low byte first, and most images do too. One made by cdrdao (a `.toc` beside the `.bin`)
has the high byte first. Its cue sheet should then say `MOTOROLA`, but often says `BINARY`: a MechWarrior 3 image does
(mw3-re issue 29). Copied as they are, such samples play as white noise.

So the samples say. In the right order a sample is close to the one before it in its channel; in the wrong order it has
nothing to do with it. Over 32 frames spread through the track, the squared steps are divided by the squared samples:

| Image | Low byte first | High byte first |
|---|---|---|
| usual, tracks 2 and 3 | 0.002, 0.001 | 2.0, 2.0 |
| cdrdao's, tracks 2 and 3 | 2.0, 2.0 | 0.002, 0.001 |

The order whose number is more than four times smaller is taken. When neither is (silence, or a track of noise), the cue's
word is. `cue_audio_file_swapped` asks the same of a `trackNN.wav` written before the samples were looked at, so a game can
play it right without a new setup. It knows such a file by its header; a player's own files are never touched.

## Other files

A cue sheet can also name files that aren't raw sound. Copied as samples they are noise, so each file is looked at first
(`cue_sound`, `src/cue_sound.cpp`):

- **By its first bytes.** RIFF/WAVE, FORM/AIFF, fLaC and OggS name themselves. Raw sound can begin with an MP3 frame's two
  bytes by chance (FF FB is an ordinary sample), so an MP3 is one with an ID3 tag, or with 4 frames in a row, each where
  the one before it ends (2, when the file ends there). A file of whole CD frames (2352 bytes) that the cue calls BINARY
  or MOTOROLA needs 16, with a tag or without.
- **Else by its extension, then the cue's word.** With neither, it is raw. A file called .wav or .aiff with no such header
  is raw when it is whole CD frames.

| File | What is written |
|---|---|
| raw sound | `trackNN.wav`, its bytes put in order as above |
| a WAV of CD sound (44100 Hz, 16-bit, stereo) | `trackNN.wav`, its samples by the cue's times, several tracks in one file too |
| any other, alone in its file, of a kind in `plays` | the file itself, `trackNN.<kind>`, a pregap in it kept |
| the rest | nothing; `left` says which tracks and why (`cue_left_words`), or `err` when the caller doesn't take `left` |

`plays` is what the game's own player decodes; the kit decodes nothing.

## Inside an archive

The walk (`src/sources.cpp`) goes by the names, and reads only a .wav's first bytes. `Found::audio` lists the tracks that can
be copied as samples, each once, with where it starts and ends in its file; `Found::audio_other` the rest.

An archive is read once, in order, and one .bin can hold the game's data and all its music. So `CueStream`
(`rekit/cue_stream.h`) sits on the entry as it is read: the image's reader takes the data, and the tracks of that entry are
written from the same bytes, as many as it holds. `finish` reads on to the last track's end, which the image's reader has no
need of. The files are `write_cue_audio`'s, byte for byte: the same header, the same kinds copied under `plays`, the same
words for the player (`left`). Which byte comes first can be told only from samples spread through the track, so a track with
the high byte first is put in order after it is written.

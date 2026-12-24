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

A cue whose tracks are MP3, FLAC or Ogg files isn't handled: their bytes would be copied as samples.

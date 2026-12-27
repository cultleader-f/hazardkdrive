# dr_libs

Single-header audio decoders by David Reid (mackron):

- `dr_mp3.h` 0.7.5 - MP3 decoding
- `dr_wav.h` 0.14.7 - WAV decoding, including MS-ADPCM and IMA-ADPCM

`client/snd_mem.c` includes both and compiles their code into hazardkdrive; there
is nothing to link or to copy next to `kdrive.exe`.

Dual-licensed under the public domain (Unlicense) or MIT No Attribution (MIT-0),
see the end of each file.
Source code: https://github.com/mackron/dr_libs

To update: replace the files with newer ones and update the versions above.

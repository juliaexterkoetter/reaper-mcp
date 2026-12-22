# 11: In-process loudness analysis

## Context
Mixing decisions need LUFS and true peak. The host offers CalcMediaSrcLoudness,
which displays statistics to the user, and CalculateNormalization, which blocks
until the whole source is processed and returns only an adjustment.

## Decision
Measure WAV files in the extension with a small BS.1770/EBU implementation. It is
plain file and arithmetic code: no REAPER API, no new dependency. Each timer tick
spends about 10 ms on it, keeping the single-threaded architecture. Verify that
size and modification time did not change before publishing a result. Return null
instead of a number when a measurement is undefined.

## Alternatives
Python would need NumPy/SciPy in the frozen bundle to be fast enough. FFmpeg would
add an external process and a large dependency. Host functions would block the
timer or open a window.

## Consequences
Only uncompressed mono/stereo WAV is covered. Surround weighting and other codecs
are rejected rather than approximated. True peak is an estimate bounded by the
oversampling factor. The tool reads a local file chosen by the client and returns
statistics only, never audio content.

Sources: ITU-R BS.1770-4, https://www.itu.int/rec/R-REC-BS.1770 ;
EBU Tech 3341 and 3342, https://tech.ebu.ch/loudness .

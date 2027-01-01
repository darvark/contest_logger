# GTTY modem sources

These files are copied from the local checkout of
https://github.com/darvark/GTTY at commit
`06a7685ba97f129b9dbbc97a2758869f2124a604`. The corresponding files in
the local GTTY checkout had no uncommitted changes when copied.
The only local change is `Codec2Demod::ready()`, which lets the logger reject
failed codec2 initialization rather than silently presenting a decoder.

The files retain their original copyright notices and SPDX license identifiers:
GPL-3.0-or-later. See the project-wide GPL-3.0 license in `../../LICENSE`.
GTTY's upstream is https://github.com/gjyoung1974/GTTY. Its packaging copyright
file identifies Gordon Young, Christoph Berg, Stephane Montpetit and zcsahok
as contributors.
These sources are currently required by the native decoder, Baudot encoder,
modulator and audio input buffer. Their headers also depend on the imported
DSP, demodulator interface and parameter definitions. The code is compiled
into `logger_rtty`; a local GTTY checkout or a running GTTY process is not
required. Replacing it would require another compatible modem implementation
and does not remove the license obligations for code derived from GTTY.

The optional codec2 decoder links against codec2 and libsamplerate. In the
locally tested Debian packages, codec2 is LGPL-2.1-or-later and libsamplerate
is BSD-2-clause; consult the actual distributions' license notices when
packaging these libraries.

The modulator feeds a finite AFSK waveform generator and experimental audio
sequencing. This is not connected to the UI or a usable TX path.

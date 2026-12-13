# Mutable Instruments patches

Copies of two Clouds files (eurorack, Emilie Gillet, MIT) with a minimal fix each. They are found
before `evoPlugin/libs/eurorack` (include path / source list in `CMakeLists.txt`); the submodule
itself is left untouched.

| file | fix |
|---|---|
| `clouds/dsp/window.h` | `Window::Start()` sets `done_ = false` (and `half_ = false`). Without it a WSOLA window, once started, stays "done": the STRETCH mode plays for a few ms then falls silent (reproduced with the processor alone, at 32 kHz) |
| `clouds/dsp/correlator.cc` | no shift by 32 when the candidate is word aligned: undefined in C++, 0 on the module's Cortex-M4, the unshifted word on x86 / arm64 |

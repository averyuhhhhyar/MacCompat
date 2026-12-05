---
name: realtime-audio-engineering
description: For the later audio/MIDI milestone, design and validate bounded callbacks, buffers, clocks and Core Audio translation over PipeWire or JACK.
---

1. Define the client contract before choosing a backend: sample rate/format, channel
   layout, interleaving, frame count range, device clock and maximum callback time.
   Keep Core Audio/MIDI types independent of PipeWire/JACK. SDL is never an audio path.
2. Split setup/control from rendering. Allocate, initialize and touch bounded buffers
   before activation. In real-time callbacks prohibit allocation/deallocation, blocking,
   filesystem access, logging and unnecessary locks. Verify atomics are actually
   lock-free on the target. For a single-producer/single-consumer queue specify
   ownership, publication order, capacity and a nonblocking overflow policy.
3. Map backend frame positions and timestamps to one declared clock. Define behavior
   for quantum/rate changes, discontinuities, underruns and MIDI events at block
   boundaries. Never assume two devices' clocks advance in lockstep.
4. Exercise the renderer offline at small, odd and changing block sizes; verify
   samples, silence and event offsets. Then measure worst-case callback duration
   and xruns on the native backend; drain preallocated telemetry off the audio thread.
   Use race/memory instrumentation separately from latency measurements.

References: [Core Audio](https://developer.apple.com/documentation/coreaudio),
[Core MIDI](https://developer.apple.com/documentation/coremidi),
[PipeWire](https://docs.pipewire.org/) and [JACK API](https://jackaudio.org/api/).

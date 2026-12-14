# PSVshell — single translucent performance HUD

Experimental replacement for the original Electry PSVshell, compiled at upstream commit 9a47b0eb22c60bdbddd8c7b5c9f1218c7e8a3037. Same module/file PSVshell.skprx. No VitaShell runtime changes. Original clock hooks/profile loading remain; no clock editing menu. The old OSD/full/FPS-only renderers and input interception hooks are removed, not cycled.

- SELECT + UP activates; SELECT + DOWN deactivates. Initially hidden. Neither combo blocks ordinary app input.
- White monospaced Terminus 8x14 text, rounded translucent panel, 440x154 pixels in upper left of supported 32-bit framebuffers (at least 452x166; original resolution unchanged).
- Per-core system CPU load; overall mean of valid active cores, CPU MHz and GPU ES4 MHz; invalid/offline cores N/A.
- RAM, CDRAM/VRAM and physically contiguous memory show process budgets, used/total MiB and percent; swap N/A, not equated to PHYCONT.
- Frame submission interval measured in microseconds; FPS published from accumulated samples every 1000 ms, graph 96 real frame intervals, 0–50 ms scale. No fake 1 ms samples or 1 kHz drawing (display 60 Hz); 1 ms spikes are preserved in timing, graph has a finite pixel scale. FPS may reflect submissions rather than actual unique displayed frames.
- GPU frequency is real. Optional experimental `GPU ACT~` is a fraction of valid 10 ms snapshots in which selected rendering clocks are on, using a read-only SGX543 clock-gate status register. NOT calibrated GPU busy time. Default off: create an empty `ur0:data/psvshell-gpu-experimental` file and reboot to opt in; remove it and reboot to disable. Only recognized SceGpuEs4 fingerprints and exact code signatures are accepted. No GPU MMIO writes or extra plugin. If insufficient valid samples, N/A. Driver acquisition adapted from MIT-licensed shoui520/psp2-cex-gpues4-prof; see GPU-PROF-LICENSE. Register interpretation from generic SGX543 documentation; hardware validation needed.
- HUD texture/text/graph rebuild at 1000 ms; frame timing continues per accepted submission. CPU and RAM polling at 1000 ms. Framebuffer alpha blend per submission; repeated submission of unmodified buffer may darken it; test native and lower-resolution apps. No hardware validation. Original 3.60/3.65 assumptions remain. Do not load two copies; back up existing plugin. Keep upstream author and font notices.

The artifact is a newly rebuilt original module, not a binary patch of the supplied file. SHA-256 and SELF header checked by CI.

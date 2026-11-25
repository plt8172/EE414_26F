# Lab 4 host behavior tests

These tests include the production `main.c` directly, so its static state handlers
are exercised without hardware. The stubs replace SDK drivers and peripherals;
they do not model interrupt timing, SoftDevice scheduling, electrical behavior,
or the KWS model.

Run with:

```sh
make -C examples/peripheral/ee40014_lab4_team22/tests test
```

The suite locks the user-visible behavior that the power/runtime refactor must
preserve: clock wrap and redraw, screen and gesture timeouts, proximity wake,
clock and gallery gestures, listening while the panel is off, and CTS time
application. It also checks delayed-tick catch-up, scheduler coalescing, and the
race where a new tick arrives while the prior tick handler is still running.

`test_audio.c` includes the production audio stream implementation with a separate
mock of PDM, HFCLK, and the retry timer. It covers startup cancellation, asynchronous
stop/restart, DMA ownership, copied PCM contents, startup discard, FIFO saturation,
discontinuity placement, and counter wrap. Both suites run under `make test`.

The Makefile uses macOS linker dead stripping for unused firmware entry points.

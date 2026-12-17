Lotus58 wireless split keyboard ZMK firmware for nRF nice!nano and analogues with ZMK dongle mode.

Support editing keymap via https://nickcoutsos.github.io/keymap-editor/ and via https://zmk.studio/ ZMK Studio.

The dongle display shows the left and right battery percentages in white on a black
background. Some ProMicro nRF52840 clones report 100% while USB power is present,
so the display holds the last non-100 reading without showing a charging marker.
The halves refresh battery measurements every 60 seconds while active; their idle
timeout is aligned with the 25-minute deep-sleep timeout so reports continue until
they sleep.

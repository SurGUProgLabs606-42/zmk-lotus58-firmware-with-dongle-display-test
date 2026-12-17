Lotus58 wireless split keyboard ZMK firmware for nRF nice!nano and analogues with ZMK dongle mode.

Support editing keymap via https://nickcoutsos.github.io/keymap-editor/ and via https://zmk.studio/ ZMK Studio.

The dongle display shows the left and right battery percentages in white on a black
background. These ProMicro nRF52840 boards report 100% while USB power is present,
so the display keeps the previous percentage and shows a lightning bolt until the
reported value drops back to the battery reading. The BLE battery report does not
include a dedicated charging flag, so the bolt is inferred from that 100% transition.

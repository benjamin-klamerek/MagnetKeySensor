# Firmware version

Whenever a validated change modifies `src/sensor.c`, increment the integer
`FIRMWARE_VERSION` defined in that file once for that change, including when
the change is only a correction or refactoring. Do not increment it for changes
that do not modify `src/sensor.c`. The version is exposed as an unsigned
16-bit integer; do not silently wrap it when the limit is reached.

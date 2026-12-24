#pragma once

// Firmware version, a whole number. To publish an update over the air:
//   1. bump this, commit and push
//   2. tag that commit "v<N>" (e.g. git tag v2 && git push origin v2)
// GitHub Actions builds it and attaches firmware.bin to a release; boards
// running an older version install it overnight (see ota.h). The workflow
// refuses a tag that doesn't match this number.
#define FW_VERSION 3

#pragma once
// The DSP firmware (sdmc:/3ds/dspfirm.cdc) dumped from the console's Home
// Menu when the SD card doesn't have it, as DSP1 does (dsp_dump.cpp). Before
// ndspInit; quick when the file is there (one open).

namespace nectar::platform {

void dump_dsp_firmware_if_missing();

} // namespace nectar::platform

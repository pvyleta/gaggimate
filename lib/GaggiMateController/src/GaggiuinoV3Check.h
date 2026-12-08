#ifndef GAGGIUINO_V3_CHECK_H
#define GAGGIUINO_V3_CHECK_H

#include "ControllerConfig.h"

#ifdef GAGGIUINO_V3
// Confirms that the hardware behind the pins in `config` is what the Gaggiuino PCB v3 carries:
//  - a MAX31855 on the software-SPI pins, with a well-formed and steady cold-junction reading;
//  - the ADS1x15 this build was compiled for (ADS1015 or ADS1115) on the pressure I2C pins, told apart by how long
//    a conversion takes at the slowest data rate.
// It only reads. It does not drive a load pin, so it is safe to run before any output is set up. Every check runs
// and logs its own result; the return value is true only when all of them pass. The decisions are in BoardCheck.h.
bool verifyGaggiuinoV3Hardware(const ControllerConfig &config);
#endif

#endif // GAGGIUINO_V3_CHECK_H

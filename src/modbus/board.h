#ifndef MODBUS_BOARD_H
#define MODBUS_BOARD_H

#include <stdint.h>

// Optional board hooks. The template returns "no board data"; a device
// project can override them in its own .cpp to expose PCF8574/relay inputs
// and outputs without forking modbus.cpp.
bool modbusBoardReadInput(uint16_t index);
bool modbusBoardReadOutput(uint16_t index);
bool modbusBoardWriteOutput(uint16_t index, bool on);

// Raw (uninverted) PCF/GPIO bits for diagnostics registers. Defaults to the
// logical hooks when a board does not need a separate raw view.
bool modbusBoardReadInputRaw(uint16_t index);
bool modbusBoardReadOutputRaw(uint16_t index);

// Write an analog output (DAC/PWM) by GPIO. Board projects with DAC hardware
// must override this; the template has none and returns false.
bool modbusBoardWriteAnalog(uint8_t gpio, uint16_t value);

#endif

# Encoder RPM Measurement Documentation

**Project:** STM32-Based DC Motor Speed Controller

### 1. Encoder Configuration

The STM32 NUCLEO-L476RG uses TIM3 in encoder mode to measure the rotational speed of the DC motor.

- Encoder Channel A: PA6 (TIM3_CH1)
- Encoder Channel B: PA7 (TIM3_CH2)
- Timer Prescaler: 0
- Counter Period: 65535 (16-bit counter)

The encoder generates quadrature signals as the motor rotates. TIM3 counts these signals to track motor rotation and direction.

### 2. Encoder Counts per Revolution (CPR)

The selected motor is the Adafruit N20 DC Motor with Magnetic Encoder (Product #4638).

According to the manufacturer:

- Encoder resolution: 14 counts per motor-shaft revolution (manufacturer's counting method)
- Gear ratio: 1:50
- Output-shaft count reference: 14 × 50 = 700 counts per revolution

However, STM32 TIM3 can use quadrature x4 decoding, which counts edges from both encoder channels.

The current firmware uses **1400 counts per output-shaft revolution as a provisional value**. The effective CPR must be verified against the actual encoder configuration and hardware measurements before finalizing the RPM calculation.

### 3. Sampling Interval

The RPM calculation is updated approximately every **100 ms (0.1 seconds)**.

The firmware uses `HAL_GetTick()` to measure the actual elapsed time between samples.

At each update, it:

1. Reads the current TIM3 counter value.
2. Calculates the difference from the previous counter value.
3. Converts the count difference into RPM.
4. Stores the calculated speed in `motor_rpm`.

### 4. RPM Calculation

The motor speed is calculated using:

**RPM = (ΔCount × 60000) / (CPR × Δt)**

Where:

- ΔCount = Encoder count difference between samples
- CPR = Effective counts per output-shaft revolution
- Δt = Actual elapsed time in milliseconds
- 60000 = Conversion factor from milliseconds to minutes

The signed count difference allows the measurement to indicate rotation direction, assuming the counter does not advance by more than half its range between samples.

### 5. Integration and Testing

The calculated `motor_rpm` value will provide speed feedback to the PI controller.

The encoder configuration and RPM calculation code have been implemented and compiled successfully without errors.

However, the system has not yet been tested with the physical motor.

Once the hardware arrives, we will:

- Verify that the encoder counter changes correctly.
- Confirm the effective CPR by rotating the output shaft through a known number of revolutions.
- Compare the calculated RPM with an independent measurement, if available.
- Use the validated RPM measurement for closed-loop speed control.

**Current status:** Firmware implementation completed; encoder resolution and actual RPM accuracy pending hardware validation.

**References:**
- Adafruit N20 Motor: https://www.adafruit.com/product/4638
- STM32 Timer Encoder Mode: STMicroelectronics STM32L4 reference documentation.
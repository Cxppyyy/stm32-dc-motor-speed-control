# STM32-Based DC Motor Speed Controller

EENG 3910: Embedded System Design
University of North Texas | Fall 2026

Developed by Hunter Capulong and Yeonwoo Jeong.

## Project Overview

An STM32-based DC motor speed controller implementing open-loop PWM control and closed-loop PI speed regulation using quadrature encoder feedback and UART communication.

## Features

- 1 kHz PWM motor control
- Quadrature encoder feedback
- Real-time RPM estimation
- Closed-loop PI speed regulation
- Integral anti-windup
- UART command interface
- Software stop functionality
- Encoder and control timing fault protection

## Hardware

- STM32 NUCLEO-L476RG
- Adafruit N20 DC gearmotor with magnetic encoder
- 2N3904 and TIP31C BJT motor driver
- 1N4001 flyback diode
- 6 V battery supply

## Peripheral Configuration

| Peripheral | Pin | Function |
|---|---|---|
| TIM2 CH2 | PB3 | PWM output |
| TIM3 CH1 | PA6 | Encoder A |
| TIM3 CH2 | PA7 | Encoder B |
| USART2 | PA2 / PA3 | UART communication |

UART baud rate: 115200

## PI Controller

- Proportional gain: 0.4
- Integral gain: 0.8
- Nominal control interval: 100 ms
- PWM output range: 0-100%
- Commandable speed range: 50-140 RPM
- Provisional encoder CPR: 700

## UART Commands

| Command | Function |
|---|---|
| HELP | Display available commands |
| STATUS | Display system status |
| PWM 0-100 | Manual duty cycle control |
| RPM 50-140 | Closed-loop speed control |
| SWEEP | Automatic PWM sweep |
| STOP | Stop the motor |
| ESC | Software stop |

## Experimental Results

### Closed-Loop Speed Regulation

| Target RPM | Measured RPM | Final PWM | Error |
|---|---|---|---|
| 50 | 49.7 | 37.9% | 0.60% |
| 75 | 74.6 | 47.3% | 0.53% |
| 100 | 100.3 | 58.7% | 0.30% |
| 125 | 125.1 | 74.2% | 0.08% |

Maximum final encoder-reported tracking error: 0.60%.

Mean absolute final tracking error: approximately 0.38%.

### Limitations

- Encoder CPR has not been independently calibrated.
- Motor driver supports single-direction operation.
- Transient response and disturbance rejection have not been quantitatively characterized.
- Fault protection mechanisms are implemented but have not undergone formal fault-injection testing.

## Repository Structure

- `firmware/`: STM32CubeIDE firmware project
- `docs/`: Experimental documentation
- `main`: Final integrated implementation
- `encoder-rpm`: Encoder development branch
- `closed-loop-pi`: PI controller development branch

See [RPM Measurement Documentation](docs/RPM_Measurement.md) for open-loop experimental results.

## Contributors

### Hunter Capulong
- PWM and UART firmware
- PI controller implementation
- System integration
- Repository management
- Presentation and demonstration video

### Yeonwoo Jeong
- Encoder interface and RPM calculation
- BJT motor driver implementation
- Hardware verification
- Experimental documentation
- Final project report

## Project Status

Completed and experimentally validated for the EENG 3910 Fall 2026 final project.


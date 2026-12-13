#include "project.h"
#include <stdio.h>
#include <stdint.h>

#define PWM_PERIOD       999u
#define PWM_LOW          600u
#define PWM_HIGH         800u

#define PULSES_PER_REV   20u
#define MEASURE_TIME_MS  1000u
#define NO_PULSE_LIMIT   3u

volatile uint32_t pulseCount = 0u;
volatile uint32_t measuredPulses = 0u;

volatile uint8_t measurementReady = 0u;
volatile uint8_t skipWindow = 0u;

uint8_t motorMode = 0u;
uint8_t noPulseCount = 0u;

uint16_t pwmValue = 0u;

char buffer[128];

CY_ISR(Sensor_Handler)
{
    Sensor_Input_ClearInterrupt();
    pulseCount++;
}

CY_ISR(Timer_Handler)
{
    uint8_t state;

    Timer_Measure_ReadStatusRegister();

    state = CyEnterCriticalSection();

    if (skipWindow != 0u)
    {
        skipWindow = 0u;
        pulseCount = 0u;
    }
    else
    {
        measuredPulses = pulseCount;
        pulseCount = 0u;
        measurementReady = 1u;
    }

    CyExitCriticalSection(state);
}

void Motor_SetMode(uint8_t mode)
{
    uint8_t state;

    PWM_Motor_WriteCompare(0u);

    Motor_IN1_Write(0u);
    Motor_IN2_Write(0u);

    switch (mode)
    {
        case 1u:
            pwmValue = PWM_LOW;
            break;

        case 2u:
            pwmValue = PWM_HIGH;
            break;

        default:
            pwmValue = 0u;
            mode = 0u;
            break;
    }

    state = CyEnterCriticalSection();

    motorMode = mode;
    pulseCount = 0u;
    measuredPulses = 0u;
    measurementReady = 0u;
    skipWindow = 1u;
    noPulseCount = 0u;

    if (motorMode != 0u)
    {
        Motor_IN1_Write(1u);
        Motor_IN2_Write(0u);

        PWM_Motor_WriteCompare(pwmValue);
    }

    CyExitCriticalSection(state);

    if (motorMode == 1u)
    {
        UART_Debug_PutString(
            "\r\nMODE 1: PWM = 60%\r\n");
    }
    else if (motorMode == 2u)
    {
        UART_Debug_PutString(
            "\r\nMODE 2: PWM = 80%\r\n");
    }
    else
    {
        UART_Debug_PutString(
            "\r\nMOTOR STOP\r\n");
    }
}

uint32_t Calculate_RPM(uint32_t pulses)
{
    return (uint32_t)(
        ((uint64_t)pulses * 60000u) /
        (PULSES_PER_REV * MEASURE_TIME_MS)
    );
}

int main(void)
{
    uint8_t command;
    uint8_t state;
    uint8_t ready;

    uint32_t pulses;
    uint32_t rpm;

    Motor_IN1_Write(0u);
    Motor_IN2_Write(0u);

    PWM_Motor_Start();
    PWM_Motor_WritePeriod(PWM_PERIOD);
    PWM_Motor_WriteCompare(0u);

    UART_Debug_Start();

    Sensor_Input_ClearInterrupt();

    isr_Sensor_StartEx(Sensor_Handler);
    isr_Timer_StartEx(Timer_Handler);

    Timer_Measure_Start();

    CyGlobalIntEnable;

    UART_Debug_PutString(
        "\r\n============================\r\n"
        "MOTOR SPEED CONTROLLER\r\n"
        "============================\r\n"
        "1 - PWM 60%\r\n"
        "2 - PWM 80%\r\n"
        "0 - STOP\r\n"
        "============================\r\n"
    );

    Motor_SetMode(0u);

    for (;;)
    {
        command = UART_Debug_GetChar();

        switch (command)
        {
            case '1':
                Motor_SetMode(1u);
                break;

            case '2':
                Motor_SetMode(2u);
                break;

            case '0':
                Motor_SetMode(0u);
                break;

            case 0u:
            case '\r':
            case '\n':
                break;

            default:
                UART_Debug_PutString(
                    "Invalid command\r\n");
                break;
        }

        state = CyEnterCriticalSection();

        ready = measurementReady;
        pulses = measuredPulses;
        measurementReady = 0u;

        CyExitCriticalSection(state);

        if (ready != 0u)
        {
            rpm = Calculate_RPM(pulses);

            sprintf(
                buffer,
                "MODE: %u | PWM: %u%% | "
                "Pulses: %lu | RPM: %lu\r\n",

                (unsigned int)motorMode,

                (unsigned int)(
                    (uint32_t)pwmValue * 100u /
                    (PWM_PERIOD + 1u)),

                (unsigned long)pulses,
                (unsigned long)rpm
            );

            UART_Debug_PutString(buffer);

            if ((motorMode != 0u) && (pulses == 0u))
            {
                noPulseCount++;

                UART_Debug_PutString(
                    "WARNING: No sensor pulses\r\n");

                if (noPulseCount >= NO_PULSE_LIMIT)
                {
                    Motor_SetMode(0u);

                    UART_Debug_PutString(
                        "ERROR: Safety stop\r\n");
                }
            }
            else
            {
                noPulseCount = 0u;
            }
        }
    }
}
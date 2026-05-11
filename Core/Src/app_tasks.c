/*
 * app_tasks.c
 *
 *  Created on: 15 mars 2026
 *      Author: soufi
 */


#include "app_tasks.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#include <stdio.h>
#include <string.h>

/* Handles générés par CubeMX dans main.c */
extern ADC_HandleTypeDef hadc1;
extern UART_HandleTypeDef huart2;

typedef enum
{
    SYS_NORMAL = 0,
    SYS_WARNING,
    SYS_CRITICAL
} SystemState_t;

typedef enum
{
    MODE_RUN = 0,
    MODE_MAINTENANCE
} SystemMode_t;

typedef struct
{
    uint32_t adcValue;
    SystemState_t state;
} SensorMsg_t;

static QueueHandle_t sensorQueue;
static SemaphoreHandle_t uartMutex;

static volatile SystemState_t currentState = SYS_NORMAL;
static volatile SystemMode_t currentMode = MODE_RUN;

static void SensorTask(void *argument);
static void ControlTask(void *argument);
static void LedTask(void *argument);
static void ButtonTask(void *argument);

static void UART_Print(const char *message)
{
    if (uartMutex != NULL)
    {
        if (xSemaphoreTake(uartMutex, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            HAL_UART_Transmit(&huart2, (uint8_t *)message, strlen(message), HAL_MAX_DELAY);
            xSemaphoreGive(uartMutex);
        }
    }
}

void App_Start(void)
{
    sensorQueue = xQueueCreate(5, sizeof(SensorMsg_t));
    uartMutex = xSemaphoreCreateMutex();

    if (sensorQueue == NULL || uartMutex == NULL)
    {
        while (1)
        {
            HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_5);
            HAL_Delay(100);
        }
    }

    xTaskCreate(SensorTask,  "Sensor",  128, NULL, 2, NULL);
    xTaskCreate(ControlTask, "Control", 128, NULL, 3, NULL);
    xTaskCreate(LedTask,     "LED",     128, NULL, 1, NULL);
    xTaskCreate(ButtonTask,  "Button",  128, NULL, 2, NULL);
}

static void SensorTask(void *argument)
{
    SensorMsg_t msg;

    while (1)
    {
        HAL_ADC_Start(&hadc1);

        if (HAL_ADC_PollForConversion(&hadc1, 10) == HAL_OK)
        {
            msg.adcValue = HAL_ADC_GetValue(&hadc1);

            if (msg.adcValue < 1500)
            {
                msg.state = SYS_NORMAL;
            }
            else if (msg.adcValue < 3000)
            {
                msg.state = SYS_WARNING;
            }
            else
            {
                msg.state = SYS_CRITICAL;
            }

            xQueueSend(sensorQueue, &msg, 0);
        }

        HAL_ADC_Stop(&hadc1);

        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

static void ControlTask(void *argument)
{
    SensorMsg_t received;
    char buffer[100];

    while (1)
    {
        if (xQueueReceive(sensorQueue, &received, portMAX_DELAY) == pdTRUE)
        {
            currentState = received.state;

            const char *stateText = "NORMAL";

            if (currentState == SYS_WARNING)
            {
                stateText = "WARNING";
            }
            else if (currentState == SYS_CRITICAL)
            {
                stateText = "CRITICAL";
            }

            snprintf(buffer, sizeof(buffer),
                     "ADC = %lu | State = %s\r\n",
                     received.adcValue,
                     stateText);

            UART_Print(buffer);
        }
    }
}

static void LedTask(void *argument)
{
    uint32_t delayMs;

    while (1)
    {
        if (currentMode == MODE_MAINTENANCE)
        {
            delayMs = 1000;
        }
        else
        {
            switch (currentState)
            {
                case SYS_NORMAL:
                    delayMs = 700;
                    break;

                case SYS_WARNING:
                    delayMs = 250;
                    break;

                case SYS_CRITICAL:
                    delayMs = 80;
                    break;

                default:
                    delayMs = 500;
                    break;
            }
        }

        HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_5);
        vTaskDelay(pdMS_TO_TICKS(delayMs));
    }
}

static void ButtonTask(void *argument)
{
    GPIO_PinState previousState = GPIO_PIN_SET;
    GPIO_PinState currentButtonState;

    while (1)
    {
        currentButtonState = HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13);

        if (previousState == GPIO_PIN_SET && currentButtonState == GPIO_PIN_RESET)
        {
            if (currentMode == MODE_RUN)
            {
                currentMode = MODE_MAINTENANCE;
                UART_Print("Mode changed: MAINTENANCE\r\n");
            }
            else
            {
                currentMode = MODE_RUN;
                UART_Print("Mode changed: RUN\r\n");
            }

            vTaskDelay(pdMS_TO_TICKS(250));
        }

        previousState = currentButtonState;

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

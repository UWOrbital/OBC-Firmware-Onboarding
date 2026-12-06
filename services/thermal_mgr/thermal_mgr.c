#include "thermal_mgr.h"
#include "errors.h"
#include "lm75bd.h"
#include "console.h"
#include "logging.h"

#include <FreeRTOS.h>
#include <os_task.h>
#include <os_queue.h>

#include <string.h>

#define THERMAL_MGR_STACK_SIZE 256U

static TaskHandle_t thermalMgrTaskHandle;
static StaticTask_t thermalMgrTaskBuffer;
static StackType_t thermalMgrTaskStack[THERMAL_MGR_STACK_SIZE];

#define THERMAL_MGR_QUEUE_LENGTH 10U
#define THERMAL_MGR_QUEUE_ITEM_SIZE sizeof(thermal_mgr_event_t)

static QueueHandle_t thermalMgrQueueHandle;
static StaticQueue_t thermalMgrQueueBuffer;
static uint8_t thermalMgrQueueStorageArea[THERMAL_MGR_QUEUE_LENGTH * THERMAL_MGR_QUEUE_ITEM_SIZE];

static void thermalMgr(void *pvParameters);

void initThermalSystemManager(lm75bd_config_t *config) {
  memset(&thermalMgrTaskBuffer, 0, sizeof(thermalMgrTaskBuffer));
  memset(thermalMgrTaskStack, 0, sizeof(thermalMgrTaskStack));
  
  thermalMgrTaskHandle = xTaskCreateStatic(
    thermalMgr, "thermalMgr", THERMAL_MGR_STACK_SIZE,
    config, 1, thermalMgrTaskStack, &thermalMgrTaskBuffer);

  memset(&thermalMgrQueueBuffer, 0, sizeof(thermalMgrQueueBuffer));
  memset(thermalMgrQueueStorageArea, 0, sizeof(thermalMgrQueueStorageArea));

  thermalMgrQueueHandle = xQueueCreateStatic(
    THERMAL_MGR_QUEUE_LENGTH, THERMAL_MGR_QUEUE_ITEM_SIZE,
    thermalMgrQueueStorageArea, &thermalMgrQueueBuffer);

}

error_code_t thermalMgrSendEvent(thermal_mgr_event_t *event) {
  if (event == NULL) {
    return ERR_CODE_INVALID_ARG;
  }

  if (thermalMgrQueueHandle == NULL) {
    return ERR_CODE_INVALID_STATE;
  }

  /* Never block: this is also called from the OS interrupt handler */
  if (xQueueSend(thermalMgrQueueHandle, event, 0) != pdPASS) {
    return ERR_CODE_QUEUE_FULL;
  }

  return ERR_CODE_SUCCESS;
}

void osHandlerLM75BD(void) {
  /* Keep the ISR short: no I2C, no decisions, no logging. The task does the work. */
  thermal_mgr_event_t event = {.type = THERMAL_MGR_EVENT_OS_INTERRUPT};
  (void)thermalMgrSendEvent(&event);
}

static void thermalMgr(void *pvParameters) {
  const lm75bd_config_t *config = (const lm75bd_config_t *)pvParameters;
  error_code_t errCode;

  while (1) {
    if ((config == NULL) || (thermalMgrQueueHandle == NULL)) {
      /* Nothing to do without a config or queue; a task must never return */
      vTaskDelay(portMAX_DELAY);
      continue;
    }

    thermal_mgr_event_t event = {0};
    if (xQueueReceive(thermalMgrQueueHandle, &event, portMAX_DELAY) != pdPASS) {
      continue;
    }

    float tempC = 0.0f;

    if (event.type == THERMAL_MGR_EVENT_MEASURE_TEMP_CMD) {
      LOG_IF_ERROR_CODE(readTempLM75BD(config->devAddr, &tempC));
      if (errCode != ERR_CODE_SUCCESS) {
        continue;
      }

      addTemperatureTelemetry(tempC);
    } else if (event.type == THERMAL_MGR_EVENT_OS_INTERRUPT) {
      /* Reading the temperature register also clears the OS output in interrupt mode */
      LOG_IF_ERROR_CODE(readTempLM75BD(config->devAddr, &tempC));
      if (errCode != ERR_CODE_SUCCESS) {
        continue;
      }

      /* OS fires rising past T_OS and falling below T_HYST */
      if (tempC > config->hysteresisThresholdCelsius) {
        overTemperatureDetected();
      } else {
        safeOperatingConditions();
      }
    } else {
      LOG_ERROR_CODE(ERR_CODE_INVALID_QUEUE_MSG);
    }
  }
}

void addTemperatureTelemetry(float tempC) {
  printConsole("Temperature telemetry: %f deg C\n", tempC);
}

void overTemperatureDetected(void) {
  printConsole("Over temperature detected!\n");
}

void safeOperatingConditions(void) { 
  printConsole("Returned to safe operating conditions!\n");
}

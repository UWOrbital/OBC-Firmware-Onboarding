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
  /* Send an event to the thermal manager queue */
  if(event == NULL) return ERR_CODE_INVALID_ARG;
  if(thermalMgrQueueHandle == NULL) return ERR_CODE_INVALID_STATE;

  if(xQueueSend(thermalMgrQueueHandle, event, (TickType_t) 0) != pdPASS) {
    return ERR_CODE_QUEUE_FULL;
  }
  
  return ERR_CODE_SUCCESS;
}

void osHandlerLM75BD(void) {
  /* Implement this function */
  thermal_mgr_event_t newEvent = {.type = THERMAL_MGR_EVENT_OS_INTERRUPT};
  BaseType_t taskWoken = pdFALSE;

  xQueueSendToFrontFromISR(thermalMgrQueueHandle, &newEvent, &taskWoken);

  portYIELD_FROM_ISR(taskWoken);


}

static void thermalMgr(void *pvParameters) {
  /* Implement this task */
  lm75bd_config_t* config = (lm75bd_config_t *) pvParameters;
  float temp;
  thermal_mgr_event_t event;

  while (1) {
    if(xQueueReceive(thermalMgrQueueHandle, & (event), portMAX_DELAY) == pdPASS) {
      error_code_t err_code = readTempLM75BD(config->devAddr, &temp);
      if(err_code != ERR_CODE_SUCCESS) {
        LOG_ERROR_CODE(err_code);
        continue;
      }
      if(event.type == THERMAL_MGR_EVENT_MEASURE_TEMP_CMD) {
        addTemperatureTelemetry(temp);
      }

      if(event.type == THERMAL_MGR_EVENT_OS_INTERRUPT) {
        if(temp > config->hysteresisThresholdCelsius) {
          overTemperatureDetected();
        }else {
          safeOperatingConditions();
        }
      }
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

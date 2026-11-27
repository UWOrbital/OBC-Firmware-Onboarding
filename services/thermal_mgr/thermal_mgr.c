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

void osHandlerLM75BD(void) {
    float temp;
    thermal_mgr_event_t event = {.type = THERMAL_MGR_EVENT_CHECK_INTERRUPT};
    error_code_t errCode = readTempLM75BD(LM75BD_OBC_I2C_ADDR,&temp);
    if (errCode!=ERR_CODE_SUCCESS) {
    LOG_ERROR_CODE(errCode);
    }
    thermalMgrSendEvent(&event);
}
error_code_t thermalMgrSendEvent(thermal_mgr_event_t *event) {
  if (event==NULL) {return ERR_CODE_INVALID_ARG;}
  BaseType_t queueResult = xQueueSend(thermalMgrQueueHandle, event, 0);
  if (queueResult!=pdPASS) {
  return ERR_CODE_UNKNOWN;
    } else {
  return ERR_CODE_SUCCESS;
}
}


static void thermalMgr(void *pvParameters) {
  /* Implement this task */
  while (1) {
    BaseType_t queueResult;
    thermal_mgr_event_t event;
    queueResult = xQueueReceive(thermalMgrQueueHandle, &event, 0);
    if ( queueResult == pdPASS ) {
        if ( event.type == THERMAL_MGR_EVENT_MEASURE_TEMP_CMD ) {
            float temp = 0.0f;
            error_code_t errCode = readTempLM75BD(LM75BD_OBC_I2C_ADDR,&temp);
            if (errCode!=ERR_CODE_SUCCESS) {
                LOG_ERROR_CODE(errCode);
            } else {
                addTemperatureTelemetry(temp);
            }
          }
        if ( event.type == THERMAL_MGR_EVENT_CHECK_INTERRUPT ) {
            float temp = 0.0f;
            error_code_t errCode = readTempLM75BD(LM75BD_OBC_I2C_ADDR,&temp);
            if (errCode!=ERR_CODE_SUCCESS) {
                LOG_ERROR_CODE(errCode);
            } else {
                if (temp>80.0f) {
                overTemperatureDetected();
                } else {
                safeOperatingConditions();
                }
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

#pragma once
#include <threads.h>
typedef mtx_t StaticSemaphore_t;
typedef void *SemaphoreHandle_t;
/// 静态互斥量 / Static mutex
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *);
void *xSemaphoreCreateBinary(void);
int xSemaphoreTake(void *,unsigned);
int xSemaphoreGive(void *);
void vSemaphoreDelete(void *);

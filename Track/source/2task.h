#ifndef __2TASK_H_
#define __2TASK_H_

void Led_task(void *pvParameters);
void Fusion_task(void *pvParameters);
void Uart_task(void *pvParameters);

#endif

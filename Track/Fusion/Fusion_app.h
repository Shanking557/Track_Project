#ifndef FUSION_APP_H
#define FUSION_APP_H

#include "Driver/icm20608.h"

void  Fusion_Init(void);
float Fusion_Update(const ICM20608_RawData *raw);

#endif
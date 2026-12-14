#ifndef PSVS_GPU_ACTIVITY_H
#define PSVS_GPU_ACTIVITY_H
#include <stdbool.h>
void psvs_gpu_init(void);
void psvs_gpu_poll(bool visible);
int psvs_gpu_get_activity(void);
#endif

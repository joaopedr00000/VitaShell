#ifndef INSTALL_JOBS_H
#define INSTALL_JOBS_H
void installJobsInit(void);
void installJobsShutdown(void);
int installJobsActive(void);
int installJobsEnqueue(const char *path, const char *titleid, uint64_t total);
void installJobsPump(void);
int installJobsCtrl(void);
void installJobsDraw(void);
#endif

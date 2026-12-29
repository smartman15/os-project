#ifndef TIMESHARING_IOCTL_H
#define TIMESHARING_IOCTL_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define TIMESHARING_DEVICE_PATH "/dev/timesharing"
#define TIMESHARING_IOC_MAGIC   'T'
#define TIMESHARING_NUM_THREADS 3

struct timesharing_status {
	__u32 running;
	__u32 active_thread;
	__u64 exec_count[TIMESHARING_NUM_THREADS];
};

#define TIMESHARING_IOC_START  _IO(TIMESHARING_IOC_MAGIC, 1)
#define TIMESHARING_IOC_STOP   _IO(TIMESHARING_IOC_MAGIC, 2)
#define TIMESHARING_IOC_STATUS _IOR(TIMESHARING_IOC_MAGIC, 3, struct timesharing_status)

#endif /* TIMESHARING_IOCTL_H */

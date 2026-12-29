#ifndef TIMESHARING_H
#define TIMESHARING_H

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/jiffies.h>
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/timer.h>
#include <linux/types.h>
#include <linux/wait.h>

#include "../userspace/timesharing_ioctl.h"

#define TIMESHARING_DEV_NAME   "timesharing"
#define TIMESHARING_CLASS_NAME "timesharing"
#define TIMESHARING_QUANTUM_MS 1000

struct timesharing_dev_state {
	dev_t dev_num;
	struct cdev cdev;
	struct class *dev_class;
	struct device *device;

	struct mutex ctrl_mutex;
	spinlock_t state_lock;
	wait_queue_head_t rr_wq;

	struct task_struct *workers[TIMESHARING_NUM_THREADS];
	struct timer_list rr_timer;

	__u32 sim_running;
	__u32 active_thread_id;
	__u64 exec_count[TIMESHARING_NUM_THREADS];
};

#endif /* TIMESHARING_H */

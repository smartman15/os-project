#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/uaccess.h>

#include "timesharing.h"

static struct timesharing_dev_state ts_state;

static bool is_worker_turn(__u32 thread_id)
{
	unsigned long flags;
	bool turn;

	spin_lock_irqsave(&ts_state.state_lock, flags);
	turn = (ts_state.sim_running == 1 && ts_state.active_thread_id == thread_id);
	spin_unlock_irqrestore(&ts_state.state_lock, flags);

	return turn;
}

static int timesharing_worker(void *data)
{
	int thread_id = (int)(long)data;
	unsigned long flags;

	pr_info("timesharing: worker %d started\n", thread_id);

	while (!kthread_should_stop()) {
		wait_event_interruptible(ts_state.rr_wq,
			kthread_should_stop() || is_worker_turn((__u32)thread_id));

		if (kthread_should_stop())
			break;

		while (!kthread_should_stop() && is_worker_turn((__u32)thread_id)) {
			spin_lock_irqsave(&ts_state.state_lock, flags);
			if (ts_state.sim_running == 1 &&
			    ts_state.active_thread_id == (__u32)thread_id) {
				ts_state.exec_count[thread_id]++;
			}
			spin_unlock_irqrestore(&ts_state.state_lock, flags);

			msleep(100);
		}
	}

	pr_info("timesharing: worker %d stopping\n", thread_id);
	return 0;
}

static void rr_timer_callback(struct timer_list *t)
{
	(void)t;

	spin_lock(&ts_state.state_lock);
	if (ts_state.sim_running == 1) {
		ts_state.active_thread_id =
			(ts_state.active_thread_id + 1) % TIMESHARING_NUM_THREADS;
		mod_timer(&ts_state.rr_timer,
			  jiffies + msecs_to_jiffies(TIMESHARING_QUANTUM_MS));
	}
	spin_unlock(&ts_state.state_lock);

	wake_up_interruptible(&ts_state.rr_wq);
}

static int timesharing_open(struct inode *inode, struct file *file)
{
	(void)inode;
	file->private_data = &ts_state;
	pr_info("timesharing: device opened\n");
	return 0;
}

static int timesharing_release(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;
	pr_info("timesharing: device closed\n");
	return 0;
}

static long timesharing_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct timesharing_status status_snap;
	unsigned long flags;
	long ret = 0;
	int i;

	(void)file;

	if (_IOC_TYPE(cmd) != TIMESHARING_IOC_MAGIC)
		return -ENOTTY;

	mutex_lock(&ts_state.ctrl_mutex);

	switch (cmd) {
	case TIMESHARING_IOC_START:
		spin_lock_irqsave(&ts_state.state_lock, flags);
		if (ts_state.sim_running) {
			spin_unlock_irqrestore(&ts_state.state_lock, flags);
			pr_info("timesharing: START ignored, already running\n");
			break;
		}
		ts_state.sim_running = 1;
		ts_state.active_thread_id = 0;
		for (i = 0; i < TIMESHARING_NUM_THREADS; i++)
			ts_state.exec_count[i] = 0;
		spin_unlock_irqrestore(&ts_state.state_lock, flags);

		mod_timer(&ts_state.rr_timer,
			  jiffies + msecs_to_jiffies(TIMESHARING_QUANTUM_MS));
		wake_up_interruptible(&ts_state.rr_wq);
		pr_info("timesharing: simulation STARTED\n");
		break;

	case TIMESHARING_IOC_STOP:
		spin_lock_irqsave(&ts_state.state_lock, flags);
		if (!ts_state.sim_running) {
			spin_unlock_irqrestore(&ts_state.state_lock, flags);
			pr_info("timesharing: STOP ignored, already stopped\n");
			break;
		}
		ts_state.sim_running = 0;
		spin_unlock_irqrestore(&ts_state.state_lock, flags);

		del_timer_sync(&ts_state.rr_timer);
		wake_up_interruptible(&ts_state.rr_wq);
		pr_info("timesharing: simulation STOPPED\n");
		break;

	case TIMESHARING_IOC_STATUS:
		spin_lock_irqsave(&ts_state.state_lock, flags);
		status_snap.running = ts_state.sim_running;
		status_snap.active_thread = ts_state.active_thread_id;
		for (i = 0; i < TIMESHARING_NUM_THREADS; i++)
			status_snap.exec_count[i] = ts_state.exec_count[i];
		spin_unlock_irqrestore(&ts_state.state_lock, flags);

		if (copy_to_user((void __user *)arg, &status_snap, sizeof(status_snap)))
			ret = -EFAULT;
		break;

	default:
		ret = -ENOTTY;
		break;
	}

	mutex_unlock(&ts_state.ctrl_mutex);
	return ret;
}

static const struct file_operations timesharing_fops = {
	.owner          = THIS_MODULE,
	.open           = timesharing_open,
	.release        = timesharing_release,
	.unlocked_ioctl = timesharing_ioctl,
};

static int __init timesharing_init(void)
{
	int ret;
	int i;

	mutex_init(&ts_state.ctrl_mutex);
	spin_lock_init(&ts_state.state_lock);
	init_waitqueue_head(&ts_state.rr_wq);
	timer_setup(&ts_state.rr_timer, rr_timer_callback, 0);

	ts_state.sim_running = 0;
	ts_state.active_thread_id = 0;
	for (i = 0; i < TIMESHARING_NUM_THREADS; i++) {
		ts_state.exec_count[i] = 0;
		ts_state.workers[i] = NULL;
	}

	ret = alloc_chrdev_region(&ts_state.dev_num, 0, 1, TIMESHARING_DEV_NAME);
	if (ret < 0) {
		pr_err("timesharing: failed to allocate chrdev region\n");
		return ret;
	}

	cdev_init(&ts_state.cdev, &timesharing_fops);
	ts_state.cdev.owner = THIS_MODULE;

	ret = cdev_add(&ts_state.cdev, ts_state.dev_num, 1);
	if (ret < 0) {
		pr_err("timesharing: failed to add cdev\n");
		goto err_unregister_chrdev;
	}

	ts_state.dev_class = class_create(TIMESHARING_CLASS_NAME);
	if (IS_ERR(ts_state.dev_class)) {
		ret = PTR_ERR(ts_state.dev_class);
		pr_err("timesharing: failed to create class\n");
		goto err_cdev_del;
	}

	for (i = 0; i < TIMESHARING_NUM_THREADS; i++) {
		ts_state.workers[i] = kthread_run(timesharing_worker,
						  (void *)(long)i,
						  "ts_worker_%d", i);
		if (IS_ERR(ts_state.workers[i])) {
			ret = PTR_ERR(ts_state.workers[i]);
			ts_state.workers[i] = NULL;
			pr_err("timesharing: failed to create worker %d\n", i);
			goto err_stop_workers;
		}
	}

	ts_state.device = device_create(ts_state.dev_class, NULL, ts_state.dev_num,
					NULL, TIMESHARING_DEV_NAME);
	if (IS_ERR(ts_state.device)) {
		ret = PTR_ERR(ts_state.device);
		pr_err("timesharing: failed to create device\n");
		goto err_stop_workers;
	}

	pr_info("timesharing: module loaded (/dev/%s)\n", TIMESHARING_DEV_NAME);
	return 0;

err_stop_workers:
	wake_up_interruptible(&ts_state.rr_wq);
	for (i = 0; i < TIMESHARING_NUM_THREADS; i++) {
		if (ts_state.workers[i]) {
			kthread_stop(ts_state.workers[i]);
			ts_state.workers[i] = NULL;
		}
	}
err_class_destroy:
	class_destroy(ts_state.dev_class);
err_cdev_del:
	cdev_del(&ts_state.cdev);
err_unregister_chrdev:
	unregister_chrdev_region(ts_state.dev_num, 1);
	return ret;
}

static void __exit timesharing_exit(void)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&ts_state.state_lock, flags);
	ts_state.sim_running = 0;
	spin_unlock_irqrestore(&ts_state.state_lock, flags);

	del_timer_sync(&ts_state.rr_timer);
	wake_up_interruptible(&ts_state.rr_wq);

	for (i = 0; i < TIMESHARING_NUM_THREADS; i++) {
		if (ts_state.workers[i]) {
			kthread_stop(ts_state.workers[i]);
			ts_state.workers[i] = NULL;
		}
	}

	device_destroy(ts_state.dev_class, ts_state.dev_num);
	class_destroy(ts_state.dev_class);
	cdev_del(&ts_state.cdev);
	unregister_chrdev_region(ts_state.dev_num, 1);
	pr_info("timesharing: module unloaded\n");
}

module_init(timesharing_init);
module_exit(timesharing_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("OS Project Group");
MODULE_DESCRIPTION("Time-Sharing System Simulation LKM (Stage 1 Skeleton)");
MODULE_VERSION("0.1");

# Time-Sharing System Simulation Using Linux Kernel Space

A Linux Kernel Module (LKM) simulation of a **Round Robin time-sharing system** running three kernel threads with a **1000 ms** time quantum on **Ubuntu 24.04 LTS (x86-64)**.

> **Note:** This project is implemented as an external **Linux Kernel Module (LKM)**. It does **not** modify the Linux kernel source tree, the system call table, or the Linux Scheduler. The three kernel threads are scheduled on top of the existing Linux Scheduler.

---

## 1. Project Overview

This project demonstrates how time-sharing and Round Robin scheduling work inside the Linux kernel space. A kernel module (`timesharing_lkm.ko`) exposes a character device (`/dev/timesharing`) that a user-space controller (`timesharing_ctl`) controls via `ioctl()` commands (`START`, `STOP`, `STATUS`).

## 2. Objectives

- Simulate a time-sharing environment using three independent kernel threads (`ts_worker_0`, `ts_worker_1`, `ts_worker_2`).
- Enforce a **1000 ms** time quantum using a kernel `timer_list`.
- Rotate execution turns using a **Round Robin** algorithm.
- Provide safe kernel-to-user communication via `/dev/timesharing` and `ioctl()`.
- Protect shared state using **Mutex**, **Spinlock**, and **Wait Queue** without busy-waiting.
- Handle `SIGINT` and `SIGTERM` gracefully in user space.

## 3. Architecture & Flow

```text
+---------------------------+          ioctl()          +----------------------------------+
|  User-Space Controller    |  START / STOP / STATUS    |      Kernel Module (LKM)         |
|    (timesharing_ctl)      | ------------------------> |      (timesharing_lkm.ko)        |
|                           | <------------------------ |                                  |
| - sigaction(SIGINT/TERM)  |   struct timesharing_     | - /dev/timesharing (cdev)        |
| - Polling STATUS (1s)     |          status           | - ctrl_mutex & state_lock        |
+---------------------------+                           | - rr_timer (1000 ms timer_list)  |
                                                        | - rr_wq (wait_queue_head_t)      |
                                                        | - 3 kthreads (ts_worker_0..2)    |
                                                        +----------------------------------+
```

## 4. Character Device & `ioctl()` Interface

The module registers `/dev/timesharing` using `alloc_chrdev_region()`, `cdev_init()`, `cdev_add()`, `class_create()`, and `device_create()`.

Shared definitions in `userspace/timesharing_ioctl.h`:
- `TIMESHARING_DEVICE_PATH`: `"/dev/timesharing"`
- `TIMESHARING_IOC_MAGIC`: `'T'`
- `TIMESHARING_IOC_START` (`_IO('T', 1)`): Starts the simulation, sets `active_thread_id = 0`, resets `exec_count[0..2] = 0`, and arms the 1000 ms timer.
- `TIMESHARING_IOC_STOP` (`_IO('T', 2)`): Sets `sim_running = 0`, cancels the timer with `del_timer_sync()`, and wakes all workers so they return to sleep.
- `TIMESHARING_IOC_STATUS` (`_IOR('T', 3, struct timesharing_status)`): Copies `running`, `active_thread`, and `exec_count[3]` (`__u32` and `__u64`) to user space via `copy_to_user()`.

## 5. Three Kernel Threads

Three kernel threads (`ts_worker_0`, `ts_worker_1`, `ts_worker_2`) are created once during `timesharing_init()` via `kthread_run()` and stopped during `timesharing_exit()` via `kthread_stop()`. Calling `STOP` puts them back to sleep without destroying them.

## 6. Round Robin & 1000 ms Quantum

- When `TIMESHARING_IOC_START` is called, Thread 0 runs first.
- Every `TIMESHARING_QUANTUM_MS` (**1000 ms**), the active thread switches to `(active_thread_id + 1) % 3`:
  `Thread 0 -> Thread 1 -> Thread 2 -> Thread 0 -> ...`
- While active, a worker increments its `exec_count[thread_id]` under `state_lock` and sleeps `msleep(100)` outside the lock.

## 7. Kernel Timer (`timer_list`)

- Initialized in `timesharing_init()` with `timer_setup(&ts_state.rr_timer, rr_timer_callback, 0)`.
- `rr_timer_callback()` runs in **softirq context** (no mutex, no blocking calls, no `copy_to_user()`, no `del_timer_sync()`).
- It acquires `spin_lock(&ts_state.state_lock)`, checks `sim_running == 1`, advances `active_thread_id`, re-arms itself with `mod_timer(..., jiffies + msecs_to_jiffies(1000))`, releases `state_lock`, and calls `wake_up_interruptible(&ts_state.rr_wq)`.

## 8. Wait Queue & Spinlock Synchronization

- **`ctrl_mutex`**: Serializes `unlocked_ioctl()` calls (`START`, `STOP`, `STATUS`).
- **`state_lock` (`spinlock_t`)**: Protects `sim_running`, `active_thread_id`, and `exec_count[]` using `spin_lock_irqsave()` in process context and `spin_lock()` in timer context.
- **`rr_wq` (`wait_queue_head_t`)**: Inactive workers sleep in `wait_event_interruptible()` until woken by `START`, `STOP`, `rr_timer_callback()`, or `kthread_stop()`, avoiding busy-waiting.

## 9. Project Directory Structure

```text
timesharing-project/
├── kernel/
│   ├── timesharing_lkm.c
│   ├── timesharing.h
│   └── Makefile
├── userspace/
│   ├── timesharing_ctl.c
│   ├── test_timesharing.c
│   ├── timesharing_ioctl.h
│   └── Makefile
└── README.md
```

## 10. System Requirements

- **OS:** Ubuntu 24.04 LTS
- **Architecture:** x86-64
- **Tools:** `gcc`, `make`, and Linux kernel headers matching the running kernel (`7.0.0-44-generic` or your active `uname -r`).

## 11. Preparing Ubuntu 24.04 & Kernel Headers

```bash
sudo apt update
sudo apt install -y build-essential linux-headers-$(uname -r)
```

## 12. Building the Kernel Module

```bash
cd timesharing-project/kernel
make
```

This produces `timesharing_lkm.ko`.

## 13. Building the User-Space Controller

```bash
cd timesharing-project/userspace
make
```

This produces the `timesharing_ctl` executable.

## 14. Loading the Kernel Module (`insmod`)

```bash
cd timesharing-project/kernel
sudo insmod timesharing_lkm.ko
ls -l /dev/timesharing
```

## 15. Running the Controller

```bash
cd timesharing-project/userspace
sudo ./timesharing_ctl
```

## 16. Stopping the Simulation

Press `Ctrl+C` (`SIGINT`) or send `SIGTERM` to `timesharing_ctl`. The signal handler sets `stop_requested = 1`, and `main()` cleanly sends `TIMESHARING_IOC_STOP` before closing `/dev/timesharing`.

## 17. Unloading the Kernel Module (`rmmod`)

```bash
sudo rmmod timesharing_lkm
```

## 18. Viewing Kernel Logs (`dmesg`)

```bash
sudo dmesg | grep timesharing
```

## 19. Expected Output

**User-space (`timesharing_ctl`):**
```text
Simulation started on /dev/timesharing. Press Ctrl+C to stop.
Status: RUNNING | Active Thread: 0 | Counts: [10, 0, 0]
Status: RUNNING | Active Thread: 1 | Counts: [10, 10, 0]
Status: RUNNING | Active Thread: 2 | Counts: [10, 10, 10]
Status: RUNNING | Active Thread: 0 | Counts: [20, 10, 10]
^C
Stopping simulation...
Closed /dev/timesharing cleanly.
```

**Kernel log (`dmesg`):**
```text
timesharing: worker 0 started
timesharing: worker 1 started
timesharing: worker 2 started
timesharing: module loaded (/dev/timesharing)
timesharing: device opened
timesharing: simulation STARTED
timesharing: simulation STOPPED
timesharing: device closed
timesharing: worker 0 stopping
timesharing: worker 1 stopping
timesharing: worker 2 stopping
timesharing: module unloaded
```

## 20. Common Troubleshooting

- **`open /dev/timesharing: No such file or directory`**: Ensure `timesharing_lkm.ko` is loaded (`lsmod | grep timesharing_lkm`).
- **`open /dev/timesharing: Permission denied`**: Run `./timesharing_ctl` with `sudo`.
- **`insmod: ERROR: could not insert module ... Invalid module format`**: Rebuild the module against the currently running kernel headers (`linux-headers-$(uname -r)`).
- **`rmmod: ERROR: Module timesharing_lkm is in use`**: Ensure `timesharing_ctl` has exited and closed `/dev/timesharing` first.

---

## 21. Automated Test Suite (`test_timesharing`)

`userspace/test_timesharing.c` is an automated user-space test suite that verifies `/dev/timesharing` via `ioctl()` commands (`START`, `STOP`, `STATUS`, and invalid command handling) — **not** via custom system calls.

### Prerequisites

- `timesharing_lkm.ko` must be built and loaded (`sudo insmod timesharing_lkm.ko`).
- No interactive `timesharing_ctl` instance should be running at the same time.
- Run with `sudo` so `/dev/timesharing` can be opened.

### Build & Run

```bash
cd timesharing-project/userspace
make
sudo ./test_timesharing
```

### Example Output

```text
=== Time-Sharing LKM ioctl() Test Suite ===
Device: /dev/timesharing

[PASS] Open /dev/timesharing (opened O_RDWR)
[PASS] Initial STATUS == STOPPED (running=0)
[PASS] START simulation (ioctl START returned 0)
[PASS] STATUS after START == RUNNING (running=1, active_thread=0)
[PASS] Repeated START (idempotent, no reset) (running=1, total_count 2 -> 2)
[PASS] Round Robin sequence 0 -> 1 -> 2 -> 0 (observed 0 -> 1 -> 2 -> 0 in 3050 ms)
[PASS] All 3 threads exec_count[] > 0 (Counts=[10, 10, 10])
[PASS] STOP simulation (ioctl STOP returned 0)
[PASS] STATUS after STOP == STOPPED (running=0)
[PASS] Repeated STOP (idempotent) (ioctl STOP returned 0)
[PASS] Invalid ioctl returns ENOTTY (errno == ENOTTY)

=== Test Summary ===
PASS: 11 | FAIL: 0
```

After the test suite finishes, you can run `sudo ./timesharing_ctl` interactively, stop it with `Ctrl+C`, and unload the module with `sudo rmmod timesharing_lkm`.

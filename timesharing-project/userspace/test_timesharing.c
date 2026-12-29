#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "timesharing_ioctl.h"

#define POLL_INTERVAL_US 50000   /* 50 ms polling interval */
#define RR_TIMEOUT_MS    5500    /* Tolerant timeout for 3 x 1000 ms cycle in VM */

static int pass_count = 0;
static int fail_count = 0;

static void record_result(const char *test_name, int passed, const char *detail)
{
	if (passed) {
		pass_count++;
		printf("[PASS] %s", test_name);
	} else {
		fail_count++;
		printf("[FAIL] %s", test_name);
	}

	if (detail && detail[0] != '\0')
		printf(" (%s)", detail);

	printf("\n");
}

static unsigned long long sum_exec_counts(const struct timesharing_status *st)
{
	unsigned long long total = 0;
	int i;

	for (i = 0; i < TIMESHARING_NUM_THREADS; i++)
		total += (unsigned long long)st->exec_count[i];

	return total;
}

int main(void)
{
	struct timesharing_status st;
	struct timesharing_status st_after;
	int fd = -1;
	int sim_started_by_test = 0;
	int rc;
	char msg[256];

	printf("=== Time-Sharing LKM ioctl() Test Suite ===\n");
	printf("Device: %s\n\n", TIMESHARING_DEVICE_PATH);

	/* 1. Open /dev/timesharing */
	fd = open(TIMESHARING_DEVICE_PATH, O_RDWR);
	if (fd < 0) {
		if (errno == ENOENT) {
			snprintf(msg, sizeof(msg),
				 "device not found; load module first with: sudo insmod timesharing_lkm.ko");
		} else if (errno == EACCES || errno == EPERM) {
			snprintf(msg, sizeof(msg),
				 "permission denied; run with sudo");
		} else {
			snprintf(msg, sizeof(msg), "open failed: %s", strerror(errno));
		}
		record_result("Open /dev/timesharing", 0, msg);
		goto summary;
	}
	record_result("Open /dev/timesharing", 1, "opened O_RDWR");

	/* 2. Initial STATUS: must be STOPPED (running == 0) */
	memset(&st, 0, sizeof(st));
	rc = ioctl(fd, TIMESHARING_IOC_STATUS, &st);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "ioctl STATUS failed: %s", strerror(errno));
		record_result("Initial STATUS == STOPPED", 0, msg);
		goto cleanup;
	}
	snprintf(msg, sizeof(msg), "running=%u", st.running);
	record_result("Initial STATUS == STOPPED", st.running == 0, msg);
	if (st.running != 0) {
		printf("Aborting: simulation is already running before test.\n");
		goto cleanup;
	}

	/* 3. START */
	rc = ioctl(fd, TIMESHARING_IOC_START);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "ioctl START failed: %s", strerror(errno));
		record_result("START simulation", 0, msg);
		goto cleanup;
	}
	sim_started_by_test = 1;
	record_result("START simulation", 1, "ioctl START returned 0");

	/* 4. STATUS after START: must be RUNNING (running == 1) */
	memset(&st, 0, sizeof(st));
	rc = ioctl(fd, TIMESHARING_IOC_STATUS, &st);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "ioctl STATUS failed: %s", strerror(errno));
		record_result("STATUS after START == RUNNING", 0, msg);
		goto cleanup;
	}
	snprintf(msg, sizeof(msg), "running=%u, active_thread=%u", st.running, st.active_thread);
	record_result("STATUS after START == RUNNING", st.running == 1, msg);

	/* 5. Repeated START: must succeed and not reset running simulation */
	usleep(150000); /* 150 ms so worker 0 accumulates at least 1 count */
	if (ioctl(fd, TIMESHARING_IOC_STATUS, &st) < 0) {
		record_result("Repeated START (idempotent)", 0, strerror(errno));
		goto cleanup;
	}
	rc = ioctl(fd, TIMESHARING_IOC_START);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "repeated START failed: %s", strerror(errno));
		record_result("Repeated START (idempotent)", 0, msg);
		goto cleanup;
	}
	if (ioctl(fd, TIMESHARING_IOC_STATUS, &st_after) < 0) {
		record_result("Repeated START (idempotent)", 0, strerror(errno));
		goto cleanup;
	}
	{
		unsigned long long before_total = sum_exec_counts(&st);
		unsigned long long after_total = sum_exec_counts(&st_after);
		int ok = (st_after.running == 1 && after_total >= before_total);

		snprintf(msg, sizeof(msg), "running=%u, total_count %llu -> %llu",
			 st_after.running, before_total, after_total);
		record_result("Repeated START (idempotent, no reset)", ok, msg);
	}

	/* 6. Verify Round Robin sequence 0 -> 1 -> 2 -> 0 */
	{
		int elapsed_ms = 0;
		int prev_thread = (int)st_after.active_thread;
		int expected_seq[4] = { 0, 1, 2, 0 };
		int seq_idx = 0;
		int rr_ok = 0;

		if (prev_thread == expected_seq[0])
			seq_idx = 1;

		while (elapsed_ms < RR_TIMEOUT_MS) {
			usleep(POLL_INTERVAL_US);
			elapsed_ms += POLL_INTERVAL_US / 1000;

			if (ioctl(fd, TIMESHARING_IOC_STATUS, &st) < 0) {
				snprintf(msg, sizeof(msg), "polling STATUS failed: %s",
					 strerror(errno));
				break;
			}

			if ((int)st.active_thread != prev_thread) {
				prev_thread = (int)st.active_thread;
				if (seq_idx < 4 && prev_thread == expected_seq[seq_idx]) {
					seq_idx++;
					if (seq_idx == 4) {
						rr_ok = 1;
						break;
					}
				}
			}
		}

		if (rr_ok) {
			snprintf(msg, sizeof(msg),
				 "observed 0 -> 1 -> 2 -> 0 in %d ms", elapsed_ms);
		} else {
			snprintf(msg, sizeof(msg),
				 "timeout after %d ms (seq_idx=%d, last_thread=%d)",
				 elapsed_ms, seq_idx, prev_thread);
		}
		record_result("Round Robin sequence 0 -> 1 -> 2 -> 0", rr_ok, msg);
	}

	/* 7. Verify exec_count[] incremented for all 3 threads */
	if (ioctl(fd, TIMESHARING_IOC_STATUS, &st) < 0) {
		record_result("All 3 threads exec_count[] > 0", 0, strerror(errno));
	} else {
		int counts_ok = (st.exec_count[0] > 0 &&
				 st.exec_count[1] > 0 &&
				 st.exec_count[2] > 0);
		snprintf(msg, sizeof(msg), "Counts=[%llu, %llu, %llu]",
			 (unsigned long long)st.exec_count[0],
			 (unsigned long long)st.exec_count[1],
			 (unsigned long long)st.exec_count[2]);
		record_result("All 3 threads exec_count[] > 0", counts_ok, msg);
	}

	/* 8. STOP */
	rc = ioctl(fd, TIMESHARING_IOC_STOP);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "ioctl STOP failed: %s", strerror(errno));
		record_result("STOP simulation", 0, msg);
		goto cleanup;
	}
	sim_started_by_test = 0;
	record_result("STOP simulation", 1, "ioctl STOP returned 0");

	/* 9. STATUS after STOP: must be STOPPED (running == 0) */
	memset(&st, 0, sizeof(st));
	rc = ioctl(fd, TIMESHARING_IOC_STATUS, &st);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "ioctl STATUS failed: %s", strerror(errno));
		record_result("STATUS after STOP == STOPPED", 0, msg);
	} else {
		snprintf(msg, sizeof(msg), "running=%u", st.running);
		record_result("STATUS after STOP == STOPPED", st.running == 0, msg);
	}

	/* 10. Repeated STOP: must succeed */
	rc = ioctl(fd, TIMESHARING_IOC_STOP);
	if (rc < 0) {
		snprintf(msg, sizeof(msg), "repeated STOP failed: %s", strerror(errno));
		record_result("Repeated STOP (idempotent)", 0, msg);
	} else {
		record_result("Repeated STOP (idempotent)", 1, "ioctl STOP returned 0");
	}

	/* 11. Invalid ioctl: must fail with errno == ENOTTY */
	errno = 0;
	rc = ioctl(fd, _IO(TIMESHARING_IOC_MAGIC, 99));
	if (rc < 0 && errno == ENOTTY) {
		record_result("Invalid ioctl returns ENOTTY", 1, "errno == ENOTTY");
	} else {
		snprintf(msg, sizeof(msg), "rc=%d, errno=%d (%s)",
			 rc, errno, strerror(errno));
		record_result("Invalid ioctl returns ENOTTY", 0, msg);
	}

cleanup:
	if (sim_started_by_test && fd >= 0) {
		if (ioctl(fd, TIMESHARING_IOC_STOP) < 0)
			perror("cleanup ioctl TIMESHARING_IOC_STOP");
	}
	if (fd >= 0)
		close(fd);

summary:
	printf("\n=== Test Summary ===\n");
	printf("PASS: %d | FAIL: %d\n", pass_count, fail_count);

	return (fail_count == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

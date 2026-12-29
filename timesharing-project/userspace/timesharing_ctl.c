#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "timesharing_ioctl.h"

static volatile sig_atomic_t stop_requested = 0;

static void handle_signal(int sig)
{
	(void)sig;
	stop_requested = 1;
}

int main(void)
{
	struct sigaction sa;
	struct timesharing_status status;
	int fd;

	sa.sa_handler = handle_signal;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;

	if (sigaction(SIGINT, &sa, NULL) < 0 || sigaction(SIGTERM, &sa, NULL) < 0) {
		perror("sigaction");
		return EXIT_FAILURE;
	}

	fd = open(TIMESHARING_DEVICE_PATH, O_RDWR);
	if (fd < 0) {
		perror("open " TIMESHARING_DEVICE_PATH);
		return EXIT_FAILURE;
	}

	if (ioctl(fd, TIMESHARING_IOC_START) < 0) {
		perror("ioctl TIMESHARING_IOC_START");
		close(fd);
		return EXIT_FAILURE;
	}

	printf("Simulation started on %s. Press Ctrl+C to stop.\n",
	       TIMESHARING_DEVICE_PATH);

	while (!stop_requested) {
		if (ioctl(fd, TIMESHARING_IOC_STATUS, &status) < 0) {
			perror("ioctl TIMESHARING_IOC_STATUS");
			break;
		}

		printf("Status: %s | Active Thread: %u | Counts: [%llu, %llu, %llu]\n",
		       status.running ? "RUNNING" : "STOPPED",
		       status.active_thread,
		       (unsigned long long)status.exec_count[0],
		       (unsigned long long)status.exec_count[1],
		       (unsigned long long)status.exec_count[2]);
		fflush(stdout);

		sleep(1);
	}

	printf("\nStopping simulation...\n");
	if (ioctl(fd, TIMESHARING_IOC_STOP) < 0)
		perror("ioctl TIMESHARING_IOC_STOP");

	close(fd);
	printf("Closed %s cleanly.\n", TIMESHARING_DEVICE_PATH);
	return EXIT_SUCCESS;
}

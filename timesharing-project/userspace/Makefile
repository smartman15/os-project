CC     ?= gcc
CFLAGS ?= -Wall -Wextra -O2

TARGET := timesharing_ctl
TEST_TARGET := test_timesharing

all: $(TARGET) $(TEST_TARGET)

$(TARGET): timesharing_ctl.c timesharing_ioctl.h
	$(CC) $(CFLAGS) -o $(TARGET) timesharing_ctl.c

$(TEST_TARGET): test_timesharing.c timesharing_ioctl.h
	$(CC) $(CFLAGS) -o $(TEST_TARGET) test_timesharing.c

clean:
	rm -f $(TARGET) $(TEST_TARGET)

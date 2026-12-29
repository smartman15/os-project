CC     ?= gcc
CFLAGS ?= -Wall -Wextra -O2

TARGET := timesharing_ctl
SRCS   := timesharing_ctl.c

all: $(TARGET)

$(TARGET): $(SRCS) timesharing_ioctl.h
	$(CC) $(CFLAGS) -o $(TARGET) $(SRCS)

clean:
	rm -f $(TARGET)

#include <linux/kernel.h>
#include <linux/syscalls.h>
#include <linux/printk.h>

static int aol_running = 0;

SYSCALL_DEFINE0(aol_start)
{
    if (aol_running == 1) {
        pr_info("[AOL] Time-sharing sudah berjalan.\n");
        return 0;
    }
    aol_running = 1;
    pr_info("[AOL] START dipanggil: Time-sharing DIMULAI.\n");
    return 1;
}

SYSCALL_DEFINE0(aol_stop)
{
    if (aol_running == 0) {
        pr_info("[AOL] Time-sharing sudah berhenti.\n");
        return 0;
    }
    aol_running = 0;
    pr_info("[AOL] STOP dipanggil: Time-sharing DIHENTIKAN.\n");
    return 1;
}

SYSCALL_DEFINE0(aol_status)
{
    pr_info("[AOL] STATUS dipanggil: state = %s (%d)\n",
            aol_running ? "RUNNING" : "STOPPED", aol_running);
    return aol_running;
}


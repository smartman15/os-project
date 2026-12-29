#include <stdio.h>
#include <unistd.h>
#include <sys/syscall.h>

#define SYS_AOL_START  470
#define SYS_AOL_STOP   471
#define SYS_AOL_STATUS 472

int main() {
    printf("=== TEST CUSTOM SYSTEM CALL (AOL OS) ===\n");
    printf("1. STATUS awal   : %ld\n", syscall(SYS_AOL_STATUS));
    printf("2. START         : %ld\n", syscall(SYS_AOL_START));
    printf("3. STATUS run    : %ld\n", syscall(SYS_AOL_STATUS));
    printf("4. START ulang   : %ld\n", syscall(SYS_AOL_START));
    printf("5. STOP          : %ld\n", syscall(SYS_AOL_STOP));
    printf("6. STATUS akhir  : %ld\n", syscall(SYS_AOL_STATUS));
    return 0;
}

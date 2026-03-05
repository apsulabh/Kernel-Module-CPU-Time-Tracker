#include <unistd.h>
#include <stdio.h>

// Runs some calculations for 13 seconds (on my machine)
void busy_work()
{
    // Please tweak the iteration counts to make this calculation run long enough
    volatile long long unsigned int sum = 0;
    for (int i = 0; i < 100000000; i++) {
        volatile long long unsigned int fac = 1;
        for (int j = 1; j <= 50; j++) {
            fac *= j;
        }
        sum += fac;
    }
}

int main(void)
{
    // Register PID
    pid_t pid = getpid();
    FILE *fp = fopen("/proc/mp1/status", "w");
    if (!fp) {
        perror("Can't open proc/mp1/status");
        return 1;
    }
    fprintf(fp, "%d\n", pid);
    fclose(fp);

    // Read and print /proc/mp1/status
    fp = fopen("/proc/mp1/status", "r");
    if (!fp) {
        perror("Can't open proc/mp1/status");
        return 1;
    }
    int c;
    while ((c = getc(fp)) != EOF)
        putc(c, stdout);
    fclose(fp);


    // CALCULATIONS
    busy_work();
    // CALCULATIONS

    // Read and print /proc/mp1/status
    fp = fopen("/proc/mp1/status", "r");
    if (!fp) {
        perror("Can't open proc/mp1/status");
        return 1;
    }
    // int c;
    while ((c = getc(fp)) != EOF)
        putc(c, stdout);
    fclose(fp);

    return 0;
}

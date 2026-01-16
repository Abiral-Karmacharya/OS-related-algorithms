#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PROCESSES 20

typedef struct {
    int id;
    int arrival_ms;
    int priority;       // 1 = highest
    long long burst_us;

    LARGE_INTEGER arrival_time;
    LARGE_INTEGER start_time;
    LARGE_INTEGER finish_time;

    double response_ms;
    double turnaround_ms;
    double waiting_ms;

    DWORD context_switches;
    int completed;
    long remaining_us;
} ProcessStats;

typedef struct {
    LARGE_INTEGER freq;
    double total_real_time_ms;
    DWORD total_context_switches;
} GlobalStats;

GlobalStats global;

/* High resolution time in ms */
double now_ms() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / global.freq.QuadPart;
}

/* CPU-intensive work for burst_us microseconds */
DWORD WINAPI worker(LPVOID arg) {
    long long burst_us = *(long long*)arg;
    double start = now_ms();
    volatile unsigned long long x = 0;

    while ((now_ms() - start) * 1000.0 < burst_us) {
        for (int i = 0; i < 1000; i++) x += i * i;
    }
    return 0;
}

/* Create process/thread, wait, record times */
void run_process(ProcessStats* p) {
    QueryPerformanceCounter(&p->arrival_time);

    HANDLE thread = CreateThread(NULL, 0, worker, &p->burst_us, 0, NULL);

    // Map priority (1=highest)
    SetThreadPriority(thread,
        p->priority <= 5 ? THREAD_PRIORITY_HIGHEST :
        p->priority <= 10 ? THREAD_PRIORITY_ABOVE_NORMAL :
                            THREAD_PRIORITY_NORMAL);

    QueryPerformanceCounter(&p->start_time);
    WaitForSingleObject(thread, INFINITE);
    QueryPerformanceCounter(&p->finish_time);

    CloseHandle(thread);

    global.total_context_switches += 1;
    p->context_switches = 1;
}

/* Compare functions for sorting */
int cmp_arrival(const void* a, const void* b) {
    return ((ProcessStats*)a)->arrival_ms - ((ProcessStats*)b)->arrival_ms;
}

int cmp_burst(const void* a, const void* b) {
    ProcessStats* pa = (ProcessStats*)a;
    ProcessStats* pb = (ProcessStats*)b;
    if (pa->completed) return 1;
    if (pb->completed) return -1;
    return (int)(pa->burst_us - pb->burst_us);
}

int cmp_priority(const void* a, const void* b) {
    ProcessStats* pa = (ProcessStats*)a;
    ProcessStats* pb = (ProcessStats*)b;
    if (pa->completed) return 1;
    if (pb->completed) return -1;
    return pa->priority - pb->priority; // 1 = highest
}

/* ====================== SCHEDULERS ====================== */

void schedule_fcfs(ProcessStats* p, int n) {
    qsort(p, n, sizeof(ProcessStats), cmp_arrival);
    for (int i = 0; i < n; i++) {
        Sleep(p[i].arrival_ms);
        run_process(&p[i]);
        p[i].completed = 1;
    }
}

void schedule_sjf(ProcessStats* p, int n) {
    qsort(p, n, sizeof(ProcessStats), cmp_arrival);
    int completed = 0;
    while (completed < n) {
        int idx = -1;
        long long min_burst = 1e18;
        double now = now_ms();
        for (int i = 0; i < n; i++) {
            if (!p[i].completed && p[i].arrival_ms <= now) {
                if (p[i].burst_us < min_burst) {
                    min_burst = p[i].burst_us;
                    idx = i;
                }
            }
        }
        if (idx == -1) { Sleep(1); continue; }
        run_process(&p[idx]);
        p[idx].completed = 1;
        completed++;
    }
}

void schedule_priority(ProcessStats* p, int n) {
    qsort(p, n, sizeof(ProcessStats), cmp_arrival);
    int completed = 0;
    while (completed < n) {
        int idx = -1;
        int best_pri = 1000;
        double now = now_ms();
        for (int i = 0; i < n; i++) {
            if (!p[i].completed && p[i].arrival_ms <= now) {
                if (p[i].priority < best_pri) {
                    best_pri = p[i].priority;
                    idx = i;
                }
            }
        }
        if (idx == -1) { Sleep(1); continue; }
        run_process(&p[idx]);
        p[idx].completed = 1;
        completed++;
    }
}

void schedule_rr(ProcessStats* p, int n, int quantum_ms) {
    qsort(p, n, sizeof(ProcessStats), cmp_arrival);
    for (int i = 0; i < n; i++) {
        p[i].remaining_us = p[i].burst_us;
        p[i].completed = 0;
        p[i].context_switches = 0;
        QueryPerformanceCounter(&p[i].arrival_time); // record once
    }

    int completed = 0;
    while (completed < n) {
        int progress = 0;
        for (int i = 0; i < n; i++) {
            if (p[i].completed) continue;

            // check if process has "arrived"
            double now = now_ms();
            if (p[i].arrival_ms > now) continue;

            long long slice = (p[i].remaining_us < quantum_ms * 1000LL)
                                ? p[i].remaining_us
                                : quantum_ms * 1000LL;

            // record start_time only first time
            if (p[i].remaining_us == p[i].burst_us) {
                QueryPerformanceCounter(&p[i].start_time);
            }

            // run slice
            HANDLE thread = CreateThread(NULL, 0, worker, &slice, 0, NULL);
            SetThreadPriority(thread,
                p[i].priority <= 5 ? THREAD_PRIORITY_HIGHEST :
                p[i].priority <= 10 ? THREAD_PRIORITY_ABOVE_NORMAL :
                                      THREAD_PRIORITY_NORMAL);
            WaitForSingleObject(thread, INFINITE);
            CloseHandle(thread);

            p[i].remaining_us -= slice;
            p[i].context_switches++;
            global.total_context_switches++;
            progress = 1;

            // record finish_time only when done
            if (p[i].remaining_us <= 0) {
                QueryPerformanceCounter(&p[i].finish_time);
                p[i].completed = 1;
                completed++;
            }
        }
        if (!progress) Sleep(1);
    }
}

void schedule_prr(ProcessStats* p, int n, int quantum_ms) {
    qsort(p, n, sizeof(ProcessStats), cmp_arrival);
    for (int i = 0; i < n; i++) {
        p[i].remaining_us = p[i].burst_us;
        p[i].completed = 0;
        p[i].context_switches = 0;
        QueryPerformanceCounter(&p[i].arrival_time);
    }

    int completed = 0;
    while (completed < n) {
        int highest_priority = 1000;

        /* Find highest active priority */
        double now = now_ms();
        for (int i = 0; i < n; i++) {
            if (!p[i].completed && p[i].arrival_ms <= now) {
                if (p[i].priority < highest_priority)
                    highest_priority = p[i].priority;
            }
        }

        if (highest_priority == 1000) {
            Sleep(1);
            continue;
        }

        /* Round Robin among same-priority processes */
        int progress = 0;
        for (int i = 0; i < n; i++) {
            if (p[i].completed) continue;
            if (p[i].priority != highest_priority) continue;

            now = now_ms();
            if (p[i].arrival_ms > now) continue;

            long long slice = (p[i].remaining_us < quantum_ms * 1000LL)
                                ? p[i].remaining_us
                                : quantum_ms * 1000LL;

            // Record start_time only first time
            if (p[i].remaining_us == p[i].burst_us) {
                QueryPerformanceCounter(&p[i].start_time);
            }

            // Run slice
            HANDLE thread = CreateThread(NULL, 0, worker, &slice, 0, NULL);
            SetThreadPriority(thread,
                p[i].priority <= 5 ? THREAD_PRIORITY_HIGHEST :
                p[i].priority <= 10 ? THREAD_PRIORITY_ABOVE_NORMAL :
                                      THREAD_PRIORITY_NORMAL);
            WaitForSingleObject(thread, INFINITE);
            CloseHandle(thread);

            p[i].remaining_us -= slice;
            p[i].context_switches++;
            global.total_context_switches++;
            progress = 1;

            // Record finish_time only when done
            if (p[i].remaining_us <= 0) {
                QueryPerformanceCounter(&p[i].finish_time);
                p[i].completed = 1;
                completed++;
            }
        }
        if (!progress) Sleep(1);
    }
}


/* ====================== MAIN ====================== */

int main() {
    QueryPerformanceFrequency(&global.freq);

    int n, quantum = 0;
    char algo[32];
    ProcessStats processes[MAX_PROCESSES];

    printf("=== Windows Scheduler Benchmark ===\n");
    printf("Processes: ");
    scanf("%d", &n);

    for (int i = 0; i < n; i++) {
        processes[i].id = i + 1;
        processes[i].completed = 0;
        processes[i].context_switches = 0;

        printf("\nP%d Arrival(ms): ", i + 1);
        scanf("%d", &processes[i].arrival_ms);

        int burst_ms;
        printf("P%d Burst(ms): ", i + 1);
        scanf("%d", &burst_ms);
        processes[i].burst_us = burst_ms * 1000LL;

        printf("P%d Priority (1=HIGHEST): ", i + 1);
        scanf("%d", &processes[i].priority);
    }

    printf("\nAlgorithm (1=FCFS, 2=SJF, 3=Priority, 4=RR, 5=PRR): ");
    int choice;
    scanf("%d", &choice);
    switch (choice) {
        case 1: strcpy(algo, "FCFS"); break;
        case 2: strcpy(algo, "SJF"); break;
        case 3: strcpy(algo, "Priority"); break;
        case 4:
            strcpy(algo, "RR");
            printf("Quantum(ms): ");
            scanf("%d", &quantum);
            break;
        case 5:
        strcpy(algo, "PRR");
        printf("Quantum(ms): ");
        scanf("%d", &quantum);
        break;
        default: strcpy(algo, "FCFS");
    }

    LARGE_INTEGER start, end;
    QueryPerformanceCounter(&start);

    if (strcmp(algo, "FCFS") == 0) schedule_fcfs(processes, n);
    else if (strcmp(algo, "SJF") == 0) schedule_sjf(processes, n);
    else if (strcmp(algo, "Priority") == 0) schedule_priority(processes, n);
    else if (strcmp(algo, "RR") == 0) schedule_rr(processes, n, quantum);
    else if (strcmp(algo, "PRR") == 0) schedule_prr(processes, n, quantum);

    QueryPerformanceCounter(&end);
    global.total_real_time_ms = (double)(end.QuadPart - start.QuadPart) * 1000.0 / global.freq.QuadPart;

    /* Calculate per-process metrics */
    for (int i = 0; i < n; i++) {
        processes[i].response_ms = (double)(processes[i].start_time.QuadPart - processes[i].arrival_time.QuadPart) * 1000.0 / global.freq.QuadPart;
        processes[i].turnaround_ms = (double)(processes[i].finish_time.QuadPart - processes[i].arrival_time.QuadPart) * 1000.0 / global.freq.QuadPart;
        processes[i].waiting_ms = processes[i].turnaround_ms - (processes[i].burst_us / 1000.0);
    }

    /* Display */
    printf("\nPID | Resp(ms) | TAT(ms) | Wait(ms) | CtxSw\n");
    printf("--------------------------------------------\n");

    double total_resp = 0, total_tat = 0, total_wait = 0;
    for (int i = 0; i < n; i++) {
        printf("P%-2d | %-8.2f | %-8.2f | %-8.2f | %-5lu\n",
            processes[i].id,
            processes[i].response_ms,
            processes[i].turnaround_ms,
            processes[i].waiting_ms,
            processes[i].context_switches);

        total_resp += processes[i].response_ms;
        total_tat += processes[i].turnaround_ms;
        total_wait += processes[i].waiting_ms;
    }

    printf("\n=== AVERAGES ===\n");
    printf("Avg Response: %.2f ms\n", total_resp / n);
    printf("Avg Turnaround: %.2f ms\n", total_tat / n);
    printf("Avg Waiting: %.2f ms\n", total_wait / n);
    printf("Total Context Switches: %lu\n", global.total_context_switches);
    printf("Total Real Time: %.2f ms\n", global.total_real_time_ms);
    printf("Algorithm: %s\n", algo);
    printf("System Scheduler: Windows NT Scheduler\n");

    return 0;
}
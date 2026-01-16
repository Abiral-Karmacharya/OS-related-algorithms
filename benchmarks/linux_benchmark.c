#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sched.h>
#include <string.h>
#include <time.h>

#define MAX_PROCESSES 20

typedef struct {
    int id;
    int priority;        // 1 = highest priority
    int arrival;         // arrival time in ms
    long long burst_us;  // microseconds
    
    struct timespec arrival_time;
    struct timespec start_time;
    struct timespec finish_time;
    
    long long response_us;
    long long turnaround_us;
    long long waiting_us;
    
    long context_switches;
    int completed;
} ProcessStats;

typedef struct {
    long total_context_switches;
    long long total_real_time_us;
} GlobalStats;

/* Get current time in microseconds */
long long get_time_us() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

/* Get time difference in microseconds */
long long time_diff_us(struct timespec start, struct timespec end) {
    return (end.tv_sec - start.tv_sec) * 1000000LL + 
           (end.tv_nsec - start.tv_nsec) / 1000;
}

/* Get context switches for a process */
long get_context_switches(pid_t pid) {
    char path[256];
    FILE *f;
    char line[256];
    long voluntary = 0, involuntary = 0;
    
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    f = fopen(path, "r");
    if (!f) return 0;
    
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "voluntary_ctxt_switches: %ld", &voluntary) == 1)
            continue;
        if (sscanf(line, "nonvoluntary_ctxt_switches: %ld", &involuntary) == 1)
            continue;
    }
    fclose(f);
    
    return voluntary + involuntary;
}

/* CPU-intensive work */
void do_work(long long duration_us) {
    long long start = get_time_us();
    volatile long long counter = 0;
    
    while (get_time_us() - start < duration_us) {
        counter++;
        for (int i = 0; i < 100; i++) {
            counter += i * i;
        }
    }
}

/* Child process execution */
void child_process(int id, int priority, long long burst_us, int pipe_fd) {
    struct timespec start, finish;
    long cs_start, cs_end;
    
    // Set process priority: 1=highest (nice -20), 20=lowest (nice 19)
    int nice_value = (priority - 1) * 2 - 20;  // Maps 1->-20, 10->-2, 20->18
    if (nice_value < -20) nice_value = -20;
    if (nice_value > 19) nice_value = 19;
    setpriority(PRIO_PROCESS, 0, nice_value);
    
    cs_start = get_context_switches(getpid());
    clock_gettime(CLOCK_MONOTONIC, &start);
    
    do_work(burst_us);
    
    clock_gettime(CLOCK_MONOTONIC, &finish);
    cs_end = get_context_switches(getpid());
    
    ProcessStats stats;
    stats.id = id;
    stats.start_time = start;
    stats.finish_time = finish;
    stats.context_switches = cs_end - cs_start;
    
    write(pipe_fd, &stats, sizeof(stats));
    close(pipe_fd);
    exit(0);
}

/* Comparison functions for sorting */
int cmp_arrival(const void *a, const void *b) {
    return ((ProcessStats*)a)->arrival - ((ProcessStats*)b)->arrival;
}

int cmp_burst(const void *a, const void *b) {
    if (((ProcessStats*)a)->completed) return 1;
    if (((ProcessStats*)b)->completed) return 1;
    return ((ProcessStats*)a)->burst_us - ((ProcessStats*)b)->burst_us;
}

int cmp_priority(const void *a, const void *b) {
    if (((ProcessStats*)a)->completed) return 1;
    if (((ProcessStats*)b)->completed) return 1;
    return ((ProcessStats*)a)->priority - ((ProcessStats*)b)->priority;  // 1 is highest
}

void run_scheduler(ProcessStats *processes, int n, const char *algo, int quantum, GlobalStats *global) {
    int pipes[MAX_PROCESSES][2];
    pid_t pids[MAX_PROCESSES];
    struct timespec system_start, system_end;
    
    printf("\n=== Starting %s Scheduling ===\n", algo);
    
    // Sort by arrival time first
    qsort(processes, n, sizeof(ProcessStats), cmp_arrival);
    
    clock_gettime(CLOCK_MONOTONIC, &system_start);
    
    if (strcmp(algo, "FCFS") == 0) {
        // First Come First Serve - just create in arrival order
        for (int i = 0; i < n; i++) {
            usleep(processes[i].arrival * 1000);  // Wait for arrival time
            
            pipe(pipes[i]);
            clock_gettime(CLOCK_MONOTONIC, &processes[i].arrival_time);
            
            pids[i] = fork();
            if (pids[i] == 0) {
                close(pipes[i][0]);
                child_process(processes[i].id, processes[i].priority, 
                             processes[i].burst_us, pipes[i][1]);
            }
            close(pipes[i][1]);
            
            // Wait for this process to finish before starting next (non-preemptive)
            ProcessStats stats;
            read(pipes[i][0], &stats, sizeof(stats));
            close(pipes[i][0]);
            
            processes[i].start_time = stats.start_time;
            processes[i].finish_time = stats.finish_time;
            processes[i].context_switches = stats.context_switches;
            global->total_context_switches += stats.context_switches;
            
            waitpid(pids[i], NULL, 0);
        }
    }
    else if (strcmp(algo, "SJF") == 0) {
        // Shortest Job First
        int completed = 0;
        while (completed < n) {
            // Find shortest job that has arrived
            int shortest = -1;
            long long min_burst = 1e18;
            
            for (int i = 0; i < n; i++) {
                if (!processes[i].completed && processes[i].arrival <= (get_time_us() - system_start.tv_sec * 1000000LL) / 1000) {
                    if (processes[i].burst_us < min_burst) {
                        min_burst = processes[i].burst_us;
                        shortest = i;
                    }
                }
            }
            
            if (shortest == -1) {
                usleep(1000);
                continue;
            }
            
            pipe(pipes[shortest]);
            clock_gettime(CLOCK_MONOTONIC, &processes[shortest].arrival_time);
            
            pids[shortest] = fork();
            if (pids[shortest] == 0) {
                close(pipes[shortest][0]);
                child_process(processes[shortest].id, processes[shortest].priority, 
                             processes[shortest].burst_us, pipes[shortest][1]);
            }
            close(pipes[shortest][1]);
            
            ProcessStats stats;
            read(pipes[shortest][0], &stats, sizeof(stats));
            close(pipes[shortest][0]);
            
            processes[shortest].start_time = stats.start_time;
            processes[shortest].finish_time = stats.finish_time;
            processes[shortest].context_switches = stats.context_switches;
            processes[shortest].completed = 1;
            global->total_context_switches += stats.context_switches;
            
            waitpid(pids[shortest], NULL, 0);
            completed++;
        }
    }
    else if (strcmp(algo, "Priority") == 0) {
        // Priority Scheduling (1 = highest priority)
        int completed = 0;
        while (completed < n) {
            int highest = -1;
            int min_priority = 1000;
            
            for (int i = 0; i < n; i++) {
                if (!processes[i].completed && processes[i].arrival <= (get_time_us() - system_start.tv_sec * 1000000LL) / 1000) {
                    if (processes[i].priority < min_priority) {  // Lower number = higher priority
                        min_priority = processes[i].priority;
                        highest = i;
                    }
                }
            }
            
            if (highest == -1) {
                usleep(1000);
                continue;
            }
            
            pipe(pipes[highest]);
            clock_gettime(CLOCK_MONOTONIC, &processes[highest].arrival_time);
            
            pids[highest] = fork();
            if (pids[highest] == 0) {
                close(pipes[highest][0]);
                child_process(processes[highest].id, processes[highest].priority, 
                             processes[highest].burst_us, pipes[highest][1]);
            }
            close(pipes[highest][1]);
            
            ProcessStats stats;
            read(pipes[highest][0], &stats, sizeof(stats));
            close(pipes[highest][0]);
            
            processes[highest].start_time = stats.start_time;
            processes[highest].finish_time = stats.finish_time;
            processes[highest].context_switches = stats.context_switches;
            processes[highest].completed = 1;
            global->total_context_switches += stats.context_switches;
            
            waitpid(pids[highest], NULL, 0);
            completed++;
        }
    } else if (strcmp(algo, "PRR") == 0) {
    int completed = 0;
    int remaining[n];
    long long slice_us = quantum * 1000LL;

    for (int i = 0; i < n; i++) {
        remaining[i] = processes[i].burst_us;
        processes[i].context_switches = 0;
    }

    while (completed < n) {
        int highest_priority = 1000;

        /* Find highest active priority */
        for (int i = 0; i < n; i++) {
            if (!processes[i].completed &&
                processes[i].arrival <= (get_time_us() - system_start.tv_sec * 1000000LL) / 1000) {
                if (processes[i].priority < highest_priority)
                    highest_priority = processes[i].priority;
            }
        }

        if (highest_priority == 1000) {
            usleep(1000);
            continue;
        }

        /* Round Robin among same-priority processes */
        for (int i = 0; i < n; i++) {
            if (processes[i].completed) continue;
            if (processes[i].priority != highest_priority) continue;

            if (processes[i].arrival >
                (get_time_us() - system_start.tv_sec * 1000000LL) / 1000)
                continue;

            pipe(pipes[i]);
            if (remaining[i] == processes[i].burst_us)
                clock_gettime(CLOCK_MONOTONIC, &processes[i].arrival_time);


            pids[i] = fork();
            if (pids[i] == 0) {
                close(pipes[i][0]);
                long long exec = remaining[i] > slice_us ? slice_us : remaining[i];
                child_process(processes[i].id, processes[i].priority, exec, pipes[i][1]);
            }
            close(pipes[i][1]);

            ProcessStats stats;
            read(pipes[i][0], &stats, sizeof(stats));
            close(pipes[i][0]);

            if (remaining[i] == processes[i].burst_us)
                processes[i].start_time = stats.start_time;

            long long exec = remaining[i] > slice_us ? slice_us : remaining[i];
            remaining[i] -= exec;

            processes[i].context_switches += stats.context_switches;
            global->total_context_switches += stats.context_switches;

            waitpid(pids[i], NULL, 0);

            if (remaining[i] <= 0) {
                processes[i].finish_time = stats.finish_time;
                processes[i].completed = 1;
                completed++;
            }
        }
    }
}
    else {
         // Round Robin or default - create all at arrival times
        for (int i = 0; i < n; i++) {
            usleep(processes[i].arrival * 1000);
            
            pipe(pipes[i]);
            clock_gettime(CLOCK_MONOTONIC, &processes[i].arrival_time);
            
            pids[i] = fork();
            if (pids[i] == 0) {
                close(pipes[i][0]);
                child_process(processes[i].id, processes[i].priority, 
                             processes[i].burst_us, pipes[i][1]);
            }
            close(pipes[i][1]);
        }
        
        for (int i = 0; i < n; i++) {
            ProcessStats stats;
            read(pipes[i][0], &stats, sizeof(stats));
            close(pipes[i][0]);
            
            for (int j = 0; j < n; j++) {
                if (processes[j].id == stats.id) {
                    processes[j].start_time = stats.start_time;
                    processes[j].finish_time = stats.finish_time;
                    processes[j].context_switches = stats.context_switches;
                    global->total_context_switches += stats.context_switches;
                    break;
                }
            }
            waitpid(pids[i], NULL, 0);
        }
    }
    
    clock_gettime(CLOCK_MONOTONIC, &system_end);
    global->total_real_time_us = time_diff_us(system_start, system_end);
}

int main() {
    int n, quantum = 0;
    char algo[32];
    ProcessStats processes[MAX_PROCESSES];
    GlobalStats global = {0};
    
    printf("=== Linux Real-Time Scheduler Monitor ===\n\n");
    printf("Number of processes (1-%d): ", MAX_PROCESSES);
    scanf("%d", &n);
    
    if (n < 1 || n > MAX_PROCESSES) {
        printf("Invalid number of processes\n");
        return 1;
    }
    
    for (int i = 0; i < n; i++) {
        processes[i].id = i + 1;
        processes[i].completed = 0;
        
        printf("\nProcess P%d:\n", processes[i].id);
        printf("  Arrival Time (ms): ");
        scanf("%d", &processes[i].arrival);
        
        int burst_ms;
        printf("  CPU Burst (ms): ");
        scanf("%d", &burst_ms);
        processes[i].burst_us = burst_ms * 1000LL;
        
        printf("  Priority (1-20, 1=HIGHEST): ");
        scanf("%d", &processes[i].priority);
    }
    
    printf("\nScheduling Algorithm:\n");
    printf("  1. FCFS (First Come First Serve)\n");
    printf("  2. SJF (Shortest Job First)\n");
    printf("  3. Priority\n");
    printf("  4. RR (Round Robin)\n");
    printf("  5. Priority Round Robin\n");
    printf("Choose (1-5): ");
    int choice;
    scanf("%d", &choice);
    
    switch(choice) {
        case 1: strcpy(algo, "FCFS"); break;
        case 2: strcpy(algo, "SJF"); break;
        case 3: strcpy(algo, "Priority"); break;
        case 4: 
            strcpy(algo, "RR");
            printf("Time Quantum (ms): ");
            scanf("%d", &quantum);
            break;
        case 5:
            strcpy(algo, "PRR");
            printf("Time Quantum (ms): ");
            scanf("%d", &quantum);
            break;

        default: strcpy(algo, "FCFS");
    }
    
    run_scheduler(processes, n, algo, quantum, &global);
    
    // Calculate metrics
    for (int i = 0; i < n; i++) {
        processes[i].response_us = time_diff_us(processes[i].arrival_time, processes[i].start_time);
        processes[i].turnaround_us = time_diff_us(processes[i].arrival_time, processes[i].finish_time);
        processes[i].waiting_us = processes[i].turnaround_us - processes[i].burst_us;
    }
    
    // Display results
    printf("\n=== RESULTS ===\n\n");
    printf("%-5s | %-8s | %-10s | %-10s | %-10s | %-10s | %-8s\n",
           "PID", "Arrival", "Burst(ms)", "Resp(ms)", "TAT(ms)", "Wait(ms)", "CtxSw");
    printf("---------------------------------------------------------------------------------\n");
    
    long long total_response = 0, total_tat = 0, total_wait = 0;
    
    for (int i = 0; i < n; i++) {
        printf("P%-4d | %-8d | %-10.2f | %-10.2f | %-10.2f | %-10.2f | %-8ld\n",
               processes[i].id,
               processes[i].arrival,
               processes[i].burst_us / 1000.0,
               processes[i].response_us / 1000.0,
               processes[i].turnaround_us / 1000.0,
               processes[i].waiting_us / 1000.0,
               processes[i].context_switches);
        
        total_response += processes[i].response_us;
        total_tat += processes[i].turnaround_us;
        total_wait += processes[i].waiting_us;
    }
    
    printf("\n=== AVERAGES ===\n");
    printf("Average Response Time:     %.2f ms\n", total_response / (double)n / 1000.0);
    printf("Average Turnaround Time:   %.2f ms\n", total_tat / (double)n / 1000.0);
    printf("Average Waiting Time:      %.2f ms\n", total_wait / (double)n / 1000.0);
    
    printf("\n=== GLOBAL METRICS ===\n");
    printf("Total Context Switches:    %ld\n", global.total_context_switches);
    printf("Total Real Time:           %.2f ms\n", global.total_real_time_us / 1000.0);
    printf("Algorithm Used:            %s\n", algo);
    printf("System Scheduler:          Linux CFS\n");
    
    return 0;
}
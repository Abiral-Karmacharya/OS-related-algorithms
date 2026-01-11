#include<stdio.h>

struct process {
   int pid;     
   int at;   
   int bt;   
   int bt_copy; 
   int priority;
   int ct;  
   int tat;  
   int wt;   
};

void fcfs(struct process p [], int n) {
    int time = 0;
    printf("\n-----First Come First Serve------\n");
    for (int i = 0; i < n; i++) {
        if (time < p[i].at) time = p[i].at;

        time += p[i].bt;
        p[i].ct = time;
        p[i].tat = p[i].ct - p[i].at;
        p[i].wt = p[i].tat - p[i].bt;
    }
    printf("\nPID\tAT\tBT\tCT\tTAT\tWT\n");
    for (int i = 0; i < n; i++) {
    printf("P%d\t%d\t%d\t%d\t%d\t%d\n",
           p[i].pid, p[i].at, p[i].bt, p[i].ct, p[i].tat, p[i].wt);
        }
}

void sjf(struct process p [], int n) {
    int completed = 0, time = 0, min_bt, index;
    int done[100] = {0};

    printf("\n--- SJF SCHEDULING ---\n");

    while (completed < n) {
        min_bt = 99999;
        index = -1;

        for (int i = 0; i < n; i++) {
            if (!done[i] && p[i].at <= time && p[i].bt < min_bt) {
                min_bt = p[i].bt;
                index = i;
            }
        }

        if (index == -1) {
            time++;
            continue;
        }

        time += p[index].bt;
        p[index].ct = time;
        p[index].tat = p[index].ct - p[index].at;
        p[index].wt = p[index].tat - p[index].bt;
        done[index] = 1;
        completed++;
    }

    printf("\nPID\tAT\tBT\tCT\tTAT\tWT\n");
    for (int i = 0; i < n; i++) {
        printf("P%d\t%d\t%d\t%d\t%d\t%d\n",
               p[i].pid, p[i].at, p[i].bt, p[i].ct, p[i].tat, p[i].wt);
    }
}

void rr(struct process p[], int n, int tq) {
    int time = 0, completed = 0;

    for (int i = 0; i < n; i++)
        p[i].bt_copy = p[i].bt;

    printf("\n--- ROUND ROBIN (TQ = %d) ---\n", tq);

    while (completed < n) {
        for (int i = 0; i < n; i++) {
            if (p[i].bt_copy > 0 && p[i].at <= time) {

                if (p[i].bt_copy > tq) {
                    time += tq;
                    p[i].bt_copy -= tq;
                } else {
                    time += p[i].bt_copy;
                    p[i].bt_copy = 0;
                    p[i].ct = time;
                    p[i].tat = p[i].ct - p[i].at;
                    p[i].wt = p[i].tat - p[i].bt;
                    completed++;
                }
            }
        }
    }
    printf("\nPID\tAT\tBT\tCT\tTAT\tWT\n");
    for (int i = 0; i < n; i++) {
        printf("P%d\t%d\t%d\t%d\t%d\t%d\n",
               p[i].pid, p[i].at, p[i].bt, p[i].ct, p[i].tat, p[i].wt);
    }
}

void priority(struct process p[], int n) {
    int completed = 0, time = 0, min_pri, index;
    int done[100] = {0};

    printf("\n--- PRIORITY SCHEDULING ---\n");

    while (completed < n) {
        min_pri = 99999;
        index = -1;

        for (int i = 0; i < n; i++) {
            if (!done[i] && p[i].at <= time && p[i].priority < min_pri) {
                min_pri = p[i].priority;
                index = i;
            }
        }

        if (index == -1) {
            time++;
            continue;
        }

        time += p[index].bt;
        p[index].ct = time;
        p[index].tat = p[index].ct - p[index].at;
        p[index].wt = p[index].tat - p[index].bt;
        done[index] = 1;
        completed++;
    }

    printf("\nPID\tAT\tBT\tPR\tCT\tTAT\tWT\n");
    for (int i = 0; i < n; i++) {
        printf("P%d\t%d\t%d\t%d\t%d\t%d\t%d\n",
               p[i].pid, p[i].at, p[i].bt, p[i].priority,
               p[i].ct, p[i].tat, p[i].wt);
    }
}

void main() {
    struct process p[100];
    int n, tq;
    printf("Enter how many processes are there: ");
    scanf("%d", &n);
    printf("Enter the arrival time and burst time.\n");
    for(int i = 0; i < n; i++) {
        p[i].pid = i + 1;
        printf("Process %d\nAT: ", i+1);
        scanf("%d", &p[i].at);
        printf("BT: ");
        scanf("%d", &p[i].bt);
        printf("Priority (1 = highest): ");
        scanf("%d", &p[i].priority);
    }

    fcfs(p, n);
    sjf(p, n);
    priority(p, n);

    printf("Enter the quantum time: ");
    scanf("%d", &tq);
    rr(p, n, tq);
}
# OS Process Scheduler

A CPU scheduler simulation in C for Linux. It runs real processes and controls them with signals: the scheduler forks
each process, stops it with `SIGSTOP` and resumes it with `SIGCONT`. It supports four scheduling algorithms and a
buddy memory allocator, and it logs every scheduling decision.

We built it as a team of four for the course Operating Systems (CIE 302, Fall 2021) at Zewail City.

## Highlights

- **Four algorithms:** non-preemptive Highest Priority First (HPF), Shortest Remaining Time Next (SRTN), Round Robin
  (RR) with a configurable quantum, and Shortest Job First (SJF).
- **Real processes:** `fork`/`execve`, `SIGSTOP`/`SIGCONT` for preemption, `SIGALRM` for time slices and `SIGUSR1` when
  a process finishes.
- **System V IPC:** a message queue delivers arriving processes to the scheduler, and shared memory holds the clock.
- **Buddy memory allocation** for RR and SJF: 1,024 bytes, split into blocks of 32 to 256 bytes and merged again when
  they are freed.
- **Our own data structures:** a queue, a priority queue and a linked list of process control blocks (PCBs).

## How it works

```mermaid
flowchart LR
    F[processes.txt] --> G[process_generator]
    G -- "message queue: arriving processes" --> S[scheduler]
    G -- "fork" --> C[clk]
    C -- "shared memory: current time" --> S
    S -- "fork, SIGSTOP, SIGCONT" --> P[process]
    P -- "SIGUSR1 when finished" --> S
    S --> L[scheduler.log, scheduler.pref, memory.log]
```

| File | What it does |
|---|---|
| `process_generator.c` | Reads the workload, asks for the algorithm, starts the clock and the scheduler, and sends each process at its arrival time |
| `scheduler.c` | The four algorithms, the PCB updates, the memory allocator and the statistics |
| `clk.c`, `headers.h` | The simulated clock: one tick per second |
| `process.c` | A CPU-bound process that runs for a given number of seconds |
| `test_generator.c` | Writes a random workload to `processes.txt` |
| `Queue.h`, `PriorityQueue.h`, `LinkedList.h` | The data structures |

## Build and run

You need Linux (or WSL), GCC and Make.

```bash
make
make run
```

Then choose an algorithm: 1 for HPF, 2 for SRTN, 3 for RR (it also asks for the quantum) or 4 for SJF.

**GCC 15 or newer:** `make` fails with an error about `bool`, because it is a keyword in the C standard that GCC now
uses by default. Select an older standard first:

```bash
sed -i 's/gcc /gcc -std=gnu17 /' Makefile
make
```

**Workload:** each line of `processes.txt` holds an ID, arrival time, running time, priority (a lower number is more
important) and memory size, separated by tabs. `./test_generator.out` writes a random one. `make clean` also deletes
`processes.txt`.

**Output:** `scheduler.log` lists every start, stop, resume and finish, `scheduler.pref` holds the statistics and
`memory.log` the allocations.

## Results

One run of each algorithm on the included `processes.txt` (GCC 15, December 2026):

| Process | Arrival | Running time | Priority |
|---|---|---|---|
| 1 | 2 | 10 | 2 |
| 2 | 5 | 4 | 8 |
| 3 | 7 | 3 | 4 |
| 4 | 17 | 20 | 9 |

| Algorithm | Average weighted turnaround | Average waiting (s) | CPU utilization |
|---|---|---|---|
| HPF | 2.04 | 4.00 | 94.87% |
| **SRTN** | **1.37** | **2.75** | 94.87% |
| RR, quantum 2 | 2.57 | 7.00 | 94.87% |
| SJF | 1.88 | 3.25 | 97.37% |

Weighted turnaround is the turnaround time divided by the running time, so lower is better and 1.00 means no waiting.
The average waiting times are calculated from the "finished" lines in `scheduler.log`.

- **SRTN does best** because it interrupts the long process 1 to finish the short processes 2 and 3 first.
- **HPF and SJF run the processes in the same order here** (1, 3, 2, 4). The gap between them comes from the clock,
  which only counts whole seconds, so each time can be off by about a second.

## Known limitations

- **Idle time between processes isn't handled.** If every process finishes before the next one arrives, HPF and SJF
  crash, SRTN ends early and skips the remaining processes, and RR runs the previous process again. Random workloads
  from `test_generator` can trigger this.
- **Two values in `scheduler.pref` are unreliable:** the average waiting time for RR (it adds a process's waiting time
  again at every resume) and the standard deviation of the weighted turnaround (its array is indexed incorrectly).
- **Memory requests of 16 bytes or less aren't supported.** Process 4 in the sample asks for 14 bytes and, under RR,
  gets an address range that overlaps process 1.
- **HPF and SRTN don't use the memory allocator.**

## Team

This is my fork of our [team repository](https://github.com/3bgawad/OS-project-Scheduler-). I wrote the process
generator and the HPF scheduler. My commits are under my old GitHub account, `3bgawad`.

My teammates: [Abdullah-Eisa](https://github.com/Abdullah-Eisa), [AhmedFateen](https://github.com/AhmedFateen) and
[nasremp](https://github.com/nasremp).

The course provided the clock module and some of the starter code.

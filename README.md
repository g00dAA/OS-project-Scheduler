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
- **Buddy memory allocation:** 1,024 bytes, split into blocks of 32 to 256 bytes and merged again when they are freed.
  A process that doesn't fit waits until enough memory is free.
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
| HPF | 1.95 | 3.50 | 97.37% |
| **SRTN** | **1.37** | **2.75** | 94.87% |
| RR, quantum 2 | 2.35 | 5.75 | 97.37% |
| SJF | 2.03 | 3.75 | 97.37% |

Weighted turnaround is the turnaround time divided by the running time, so lower is better and 1.00 means no waiting.

- **SRTN does best** because it interrupts the long process 1 to finish the short processes 2 and 3 first.
- **HPF and SJF run the processes in the same order here** (1, 3, 2, 4). The gap between them comes from the clock,
  which only counts whole seconds, so each time can be off by about a second.

## Limitations

- **All times are whole seconds**, so results vary slightly between runs.
- **A process can use at most 256 bytes**, the largest memory block. Larger requests are rejected and noted in
  `memory.log`.

## Changes in this fork

The original is from 2021/22. In December 2026, these problems were fixed:

- **It compiles with current GCC versions.** GCC 15 rejected the project's own definition of `bool`.
- **Idle time is handled.** When no process is ready, the scheduler now waits for the next one. Before, HPF and SJF
  crashed and SRTN ended early.
- **Processes that finish exactly when their time slice ends are handled.** RR could run such a process twice, and
  then skip later ones or never end. A rarer case could freeze the scheduler. It now handles signals only while it is
  waiting for them, and makes sure that a process has really stopped before it continues.
- **All four algorithms use the memory allocator.** It used to be only RR and SJF. Requests of 16 bytes or less now
  work, and full memory is handled; before, processes could get overlapping addresses.
- **The statistics are correct.** RR counted waiting time several times, and the standard deviation used wrong values.
- **SRTN and equal priorities:** SRTN compared outdated remaining times and could pick the wrong process. Processes
  with equal priority now run in the order they arrived.
- **Less duplicated code:** the four algorithms share the code for receiving, starting, stopping and finishing
  processes.

## Team

This is my fork of our [team repository](https://github.com/3bgawad/OS-project-Scheduler-). I wrote the process
generator and the HPF scheduler. My commits are under my old GitHub account, `3bgawad`.

My teammates: [Abdullah-Eisa](https://github.com/Abdullah-Eisa), [AhmedFateen](https://github.com/AhmedFateen) and
[nasremp](https://github.com/nasremp).

The course provided the clock module and some of the starter code.

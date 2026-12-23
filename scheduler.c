#include "headers.h"
#include "Queue.h"
#include "LinkedList.h"
#include "PriorityQueue.h"

struct PCB * pcbPointer=NULL;
enum Status{Free, Busy};

void Merge(int address, int size);
void DeAllocate_memory(int address, int size);
int Allocate_memory(int size);

//memory management arrays creation 
//Initially the memory is divided into 4 partitions each have 256 bytes
//The values stored in the array refears to block's starting address in memory
int blocks_32[32];
int blocks_64[16];
int blocks_128[8];
int blocks_256[4] = {0, 256, 512, 768};
#define MAX_BLOCK 256

struct msgbuff
{
    long mtype;
    struct processData mData;
};

int quantum;
void Handler(int signum);

void ResumeProcess()
{
    printf("Procss with pid %d\n is resumed",pcbPointer->pid);
    pcbPointer->state=Running;
    kill(pcbPointer->pid,SIGCONT);
}

void Alarm_Handler(int signum)
{
    int stat_loc;
    printf("From the alarm handler\n");
    if (pcbPointer->state==Finished)
        return;
    kill(pcbPointer->pid,SIGSTOP);
    //Wait until it has really stopped. If it was just finishing, it may have exited instead
    if (waitpid(pcbPointer->pid,&stat_loc,WUNTRACED)>0 && WIFEXITED(stat_loc))
        pcbPointer->state=Finished;
}

//SIGUSR1 and SIGALRM are blocked except while waiting here, so they can't arrive at a bad moment and get lost
sigset_t waitMask;
void WaitForSignal()
{
    sigsuspend(&waitMask);
}


//Shared by all algorithms
int algorithmNo;
int pcount;                 //processes that haven't started yet
int msgqid;
FILE *logFile, *prefFile, *memFile;
PQueue readyPQueue;         //ready queue of HPF, SRTN and SJF
Queue RR_readyQueue;        //ready queue of RR
Queue memoryQueue;          //processes that have arrived but wait for free memory

//Statistics of the finished processes
int finishedCount=0;
double sum_WTA=0;
double sum_Waiting=0;
double sum_RunningTime=0;
double *WTAArray;

int ReadyCount()
{
    return algorithmNo==3 ? getQueueSize(&RR_readyQueue) : getlength(&readyPQueue);
}

//The buddy block for a request: the next power of 2, but at least 32 bytes
int BlockSize(int bytes)
{
    int size = 32;
    while (size < bytes)
        size *= 2;
    return size;
}

//Give a process its memory and add it to the ready queue. Returns false if there isn't enough free memory
bool AdmitProcess(struct processData pData)
{
    int size = BlockSize(pData.sizeP);
    int address = Allocate_memory(size);
    if (address==-1)
        return false;
    fprintf(memFile, "\nAt time %d allocated %d bytes for process %d from %d to %d\n", getClk(), pData.sizeP, pData.id, address, address+size-1);

    //Creating PCB
    struct PCB pcbBlock;
    pcbBlock.state = NotStarted;
    pcbBlock.executionTime = 0;
    pcbBlock.remainingTime = pData.runningtime;
    pcbBlock.waitingTime = 0;
    pcbBlock.pid = -1;
    pcbBlock.mem_address = address;
    insertFirst(pData.id, pcbBlock);

    switch (algorithmNo)
    {
        case 1: push(&readyPQueue, pData.priority, pData); break;       //HPF
        case 2: push(&readyPQueue, pData.runningtime, pData); break;    //SRTN
        case 3: enqueue(&RR_readyQueue, &pData); break;                 //RR
        case 4: push(&readyPQueue, pData.runningtime, pData); break;    //SJF
    }
    return true;
}

//Receive all processes that have arrived. If no process is ready, wait for the next one
void ReceiveProcesses()
{
    struct msgbuff message;
    int receive = msgrcv(msgqid, &message, sizeof(message.mData), 0, ReadyCount()==0 ? 0 : IPC_NOWAIT);
    while (receive != -1)
    {
        struct processData pData = message.mData;
        printf("\nTime = %d process with id = %d recieved\n", getClk(), pData.id);
        if (pData.sizeP > MAX_BLOCK)
        {
            //It would wait forever
            fprintf(memFile, "\nAt time %d rejected process %d: it needs %d bytes, the largest block has %d\n", getClk(), pData.id, pData.sizeP, MAX_BLOCK);
            pcount--;
        }
        else if (!AdmitProcess(pData))
        {
            fprintf(memFile, "\nAt time %d process %d waits for %d bytes of free memory\n", getClk(), pData.id, pData.sizeP);
            enqueue(&memoryQueue, &pData);
        }
        receive = msgrcv(msgqid, &message, sizeof(message.mData), 0, IPC_NOWAIT);
    }
}

//Write one event of the current process to the log
void LogState(struct processData pData, const char *event)
{
    fprintf(logFile, "At time %d process %d %s arr %d total %d remain %d wait %d", getClk(), pData.id, event, pData.arrivaltime, pData.runningtime, pcbPointer->remainingTime, pcbPointer->waitingTime);
}

//Start or resume the process that pcbPointer points to
void RunProcess(struct processData pData)
{
    pcbPointer->waitingTime = getClk()-pData.arrivaltime-pcbPointer->executionTime;
    if (pcbPointer->state==Waiting)
    {
        LogState(pData, "resumed");
        fprintf(logFile, "\n");
        ResumeProcess();
        return;
    }

    LogState(pData, "started");
    fprintf(logFile, "\n");
    printf("\nIam forking a new process time = %d\n", getClk());
    int pid = fork();
    if (pid == -1)
        perror("error in fork");
    else if (pid == 0)
    {
        char buf[20];
        sprintf(buf,"%d",pData.runningtime);
        char *argv[] = { "./process.out",buf, 0 };
        execve(argv[0], &argv[0], NULL);
    }
    pcount--;
    pcbPointer->pid = pid;
    pcbPointer->state = Running;
}

//The time slice is over, but the process isn't finished
void StopProcess(struct processData pData, int slice)
{
    pcbPointer->executionTime += slice;
    pcbPointer->remainingTime -= slice;
    pcbPointer->state = Waiting;
    LogState(pData, "stopped");
    fprintf(logFile, "\n");
}

//Update the statistics, free the memory and admit processes that were waiting for it
void FinishProcess(struct processData pData)
{
    int TA = getClk()-pData.arrivaltime;
    double WTA = (double)TA/pData.runningtime;
    pcbPointer->executionTime = pData.runningtime;
    pcbPointer->waitingTime = TA-pData.runningtime;
    pcbPointer->remainingTime = 0;
    pcbPointer->state = Finished;
    LogState(pData, "finished");
    fprintf(logFile, " TA %d WTA %.2f\n", TA, WTA);

    WTAArray[finishedCount] = WTA;
    finishedCount++;
    sum_WTA += WTA;
    sum_Waiting += pcbPointer->waitingTime;
    sum_RunningTime += pData.runningtime;

    int size = BlockSize(pData.sizeP);
    DeAllocate_memory(pcbPointer->mem_address, size);
    fprintf(memFile, "\nAt time %d deallocated %d bytes for process %d from %d to %d\n", getClk(), pData.sizeP, pData.id, pcbPointer->mem_address, pcbPointer->mem_address+size-1);

    //Try the waiting processes in the order they arrived
    for (int i = getQueueSize(&memoryQueue); i > 0; i--)
    {
        struct processData next;
        dequeue(&memoryQueue, &next);
        if (!AdmitProcess(next))
            enqueue(&memoryQueue, &next);
    }
}

int main(int argc, char * argv[])
{
    initClk();
    signal(SIGUSR1,Handler);
    signal(SIGALRM, Alarm_Handler);
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked,SIGUSR1);
    sigaddset(&blocked,SIGALRM);
    sigprocmask(SIG_BLOCK,&blocked,&waitMask);

    struct processData pData;

    //defining the output files for write
    logFile = fopen("scheduler.log", "w");
    prefFile = fopen("scheduler.pref", "w");
    memFile = fopen("memory.log", "w");
    fprintf(logFile, "\n#At time x process y state arr w total z remain y wait k\n");
    fprintf(memFile, "\n#At time x allocated y bytes for process z from i to j\n");

    //Initialize for memory blocks all other arrays with -1
    for (int i = 0; i < 32; i++)
        blocks_32[i]=-1;
    for (int i = 0; i < 16; i++)
        blocks_64[i]=-1;
    for (int i = 0; i < 8; i++)
        blocks_128[i]=-1;

    PQueueInit(&readyPQueue);
    queueInit(&RR_readyQueue, sizeof(struct processData));
    queueInit(&memoryQueue, sizeof(struct processData));

    sscanf(argv[1], "%d", &algorithmNo);
    sscanf(argv[2],"%d",&pcount);   //scan the count of the process
    WTAArray = malloc(pcount*sizeof(double));
    msgqid = msgget(1000, 0644);
    printf("\nthe chosen algorithm is: %s\n",argv[1]);

    switch(algorithmNo)
    {
        //HPF and SJF: the ready queue is sorted by priority or by running time, and a process runs until it finishes
        case 1:
        case 4:
        while (ReadyCount()!=0 || pcount!=0)
        {
            ReceiveProcesses();
            if (ReadyCount()==0)  //nothing arrived, try again
                continue;
            pData = pop(&readyPQueue);
            pcbPointer = &(find(pData.id)->data);

            RunProcess(pData);
            WaitForSignal();
            FinishProcess(pData);
        }
        break;

        //SRTN: the ready queue is sorted by remaining time, which is compared again every second
        case 2:
        while (ReadyCount()!=0 || pcount!=0)
        {
            ReceiveProcesses();
            if (ReadyCount()==0)  //nothing arrived, try again
                continue;
            pData = pop(&readyPQueue);
            pcbPointer = &(find(pData.id)->data);

            RunProcess(pData);
            alarm(1);
            WaitForSignal();

            if (pcbPointer->state==Finished)
                FinishProcess(pData);
            else
            {
                StopProcess(pData, 1);
                push(&readyPQueue, pcbPointer->remainingTime, pData);
            }
        }
        break;

        //RR: every process runs for one quantum and then goes to the end of the queue
        case 3:
        sscanf(argv[3], "%d", &quantum);
        while (ReadyCount()!=0 || pcount!=0)
        {
            ReceiveProcesses();
            if (ReadyCount()==0)  //nothing arrived, try again
                continue;
            dequeue(&RR_readyQueue, &pData);
            pcbPointer = &(find(pData.id)->data);

            RunProcess(pData);
            alarm(quantum);
            WaitForSignal();

            if (pcbPointer->state==Finished)
                FinishProcess(pData);
            else
            {
                //If the quantum ends just before the process does, nothing remains and it finishes when resumed
                StopProcess(pData, quantum);
                enqueue(&RR_readyQueue, &pData);
            }
        }
        break;
    }
    fclose(logFile);
    fclose(memFile);

    if (finishedCount > 0)
    {
        double stdWTA = 0.00;
        double avgWTA = sum_WTA/finishedCount;
        for(int i = 0; i < finishedCount; i++){
            stdWTA += pow((WTAArray[i]-avgWTA),2);
        }
        fprintf(prefFile,"CPU Utilization = %.2f %%\n",(sum_RunningTime/getClk())*100);
        fprintf(prefFile,"Avg WTA = %.2f\n",avgWTA);
        fprintf(prefFile,"Avg Waiting = %.2f\n",sum_Waiting/finishedCount);
        fprintf(prefFile,"Std WTA = %.2f\n",sqrt(stdWTA/finishedCount));
    }
    fclose(prefFile);

    //upon termination release the clock resources
    destroyClk(false);
}


void Handler(int signum)
{
    alarm(0);  //the time slice ends with the process
    printf("Handler started\n");
    printf("from sig child pid is %d\n",pcbPointer->pid);
    int pid,stat_loc;
    kill(pcbPointer->pid,SIGCONT);  //it may have been stopped just before it could exit
    pid = waitpid(pcbPointer->pid,&stat_loc,0);
    if (pid==-1)  //already handled in Alarm_Handler
        return;
    if(WIFEXITED(stat_loc)){
        if(WEXITSTATUS(stat_loc)==0)
        {
            printf("\nProcess Finished\n");
            pcbPointer->state=Finished;
            pcbPointer->remainingTime=0;
        }
    }
}

int Allocate_memory(int size)
{
    switch (size)
    {
    case 32:
        for (int i = 0; i < 32; i++)
        {
            if(blocks_32[i]!=-1)
            {
                blocks_32[i]=-1;
                return i*size;
            }

        }


        for (int i = 0; i < 16; i++)
        {
            if(blocks_64[i]!=-1)
            {
                blocks_32[2*i+1]=(2*i+1)*size;
                blocks_64[i]=-1;
                return (2*i)*size;
            }

        }

        for (int i = 0; i < 8; i++)
        {
            if(blocks_128[i]!=-1)
            {
                blocks_64[2*i+1]=(2*i+1)*2*size;
                blocks_32[4*i+1]=(4*i+1)*size;
                blocks_128[i]=-1;
                return (4*i)*size;
            }

        }
        for (int i = 0; i < 4; i++)
        {
            if(blocks_256[i]!=-1)
            {
                blocks_128[2*i+1]=(2*i+1)*4*size;
                blocks_64[4*i+1]=(4*i+1)*2*size;
                blocks_32[8*i+1]=(8*i+1)*size;
                blocks_256[i]=-1;
                return (8*i)*size;
            }
        }

        printf("\n\n Warning! There's no enough space in memory for this process\n");
        
        break;

    case 64:
        for (int i = 0; i < 16; i++)
        {
            if(blocks_64[i]!=-1)
            {

                blocks_64[i]=-1;
                return (i)*size;
            }
        }
        for (int i = 0; i < 8; i++)
        {
            if(blocks_128[i]!=-1)
            {

                blocks_64[2*i+1]=(2*i+1)*size;
                blocks_128[i]=-1;
                return (2*i)*size;
            }
        }
        for (int i = 0; i < 4; i++)
        {
            if(blocks_256[i]!=-1)
            {

                blocks_128[2*i+1]=(2*i+1)*2*size;
                blocks_64[4*i+1]=(4*i+1)*size;
                blocks_256[i]=-1;
                return (4*i)*size;
            }
        }
        printf("\n\n Warning! There's no enough space in memory for this process\n");
        break;

    case 128:
        for (int i = 0; i < 8; i++)
        {

            if(blocks_128[i]!=-1)
            {
                blocks_128[i]=-1;
                return (i)*size;
            }
        }
        for (int i = 0; i < 4; i++)
        {

            if(blocks_256[i]!=-1)
            {
                blocks_128[2*i+1]=(2*i+1)*size;
                blocks_256[i]=-1;
                return (2*i)*size;
            }
        }
        printf("\n\n Warning! There's no enough space in memory for this process\n");
        break;

    case 256:
        for (int i = 0; i < 4; i++)
        {

            if(blocks_256[i]!=-1)
            {
                blocks_256[i]=-1;
                return (i)*size;
            }
        }
        printf("\n\n Warning! There's no enough space in memory for this process\n");
        break;

    }
    return -1;  //no free block
}

void DeAllocate_memory(int address, int size)
{
    int ratio=address/size;
    switch (size)
    {
    case 32:


        blocks_32[ratio]=address;

        break;
    
    case 64:
        blocks_64[ratio]=address;

        break;
    
    case 128:

        blocks_128[ratio]=address;

        break;

    case 256:

        blocks_256[ratio]=address;

        break;
    }

    printf("\n [256] Memory Blocks: \n");
    for (int i = 0; i < 4 ; i++) printf("%d\t", blocks_256[i]);

    printf("\n[128] Memory Blocks:\n");
    for (int i = 0; i < 8; i++) printf("%d\t", blocks_128[i]);

    printf("\n[64] Memory Blocks:\n");
    for (int i = 0; i < 16; i++) printf("%d\t", blocks_64[i]);

    printf("\n[32] Memory Blocks:\n");
    for (int i = 0; i < 32; i++) printf("%d\t", blocks_32[i]);

    printf("\n\n");


    Merge(address, size);


    printf("\n [256] Memory Blocks: \n");
    for (int i = 0; i < 4 ; i++) printf("%d\t", blocks_256[i]);

    printf("\n[128] Memory Blocks:\n");
    for (int i = 0; i < 8; i++) printf("%d\t", blocks_128[i]);

    printf("\n[64] Memory Blocks:\n");
    for (int i = 0; i < 16; i++) printf("%d\t", blocks_64[i]);

    printf("\n[32] Memory Blocks:\n");
    for (int i = 0; i < 32; i++) printf("%d\t", blocks_32[i]);

    printf("\n\n");
}

void Merge(int address, int size)
{
    //Implementation of merging memory blocks goes here
    switch (size)
    {
    case 32:
        for (int i = 0; i< 32; i+=2)
        {
          if (blocks_32[i] != -1 && blocks_32[i+1] != -1)
          {
           blocks_64[i/2]= i*size;
           blocks_32[i] = -1;
           blocks_32[i+1]=-1;
           printf("\nmemory 32 merged successfully\n");
          }
        } 

        for (int i = 0; i < 16; i+=2)
        {
            if (blocks_64[i] != -1 && blocks_64[i+1] != -1)
            {
                blocks_128[i/2] = 2*i*size;
                blocks_64[i] = -1;
                blocks_64[i+1] = -1;
                printf("\nmemory 64 merged successfully\n");
            }
        }

        for (int i = 0; i < 8; i +=2)
        {
            if (blocks_128[i] != -1 && blocks_128[i+1] != -1)
            {
                blocks_256[i/2] = 4*i*size;
                blocks_128[i] = -1;
                blocks_128[i+1] = -1;
                printf("\nmemory 128 merged successfully\n");
            }
        }
        break;
    
    case 64:
        for (int i = 0; i < 16; i+= 2)
        {
            if (blocks_64[i] != -1 && blocks_64[i+1] != -1)
            {
                blocks_128[i/2] = i*size;
                blocks_64[i] = -1;
                blocks_64[i+1] = -1;
                printf("\nmemory 64 merged successfully\n");
            }
        }

          for (int i = 0; i < 8; i +=2)
        {
            if (blocks_128[i] != -1 && blocks_128[i+1] != -1)
            {
                blocks_256[i/2] = 2*i*size;
                blocks_128[i] = -1;
                blocks_128[i+1] = -1;
                printf("\nmemory 128 merged successfully\n");
            }
        }

        break;

    case 128:
        for (int i = 0; i < 8; i +=2)
        {
            if (blocks_128[i] != -1 && blocks_128[i+1] != -1)
            {
                blocks_256[i/2] = i*size;
                blocks_128[i] = -1;
                blocks_128[i+1] = -1;
                printf("\nmemory 128 merged successfully\n");
            }
        }
        break;
    }

}

#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "nzeug.h"

#define THREADS 8

#define MAXCOL 10
#define BUFSIZE 1024*10

extern uint8_t *g_data;
extern int g_count;
extern uint8_t *g_buf;
extern char g_hosts[MAXHOST][128];
extern struct sockaddr g_addresses[MAXHOST];
extern int timeouts[MAXHOST];

void execute_loop(void stuff(uint8_t *arg), uint8_t *arg);

int file2hosts(const char *fname, char hosts[][128], struct sockaddr addrs[]);
long filesiz(FILE *f);

void writestatus();

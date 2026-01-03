#include "nzeug.h"
#include <asm-generic/socket.h>
#include <bits/getopt_core.h>
#include <bits/pthreadtypes.h>
#include <linux/limits.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>

#include "tzeug.h"

atomic_int next_job;
atomic_int jobs_done;
int total_jobs = 0;

pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t work_avl = PTHREAD_COND_INITIALIZER;
pthread_cond_t all_done = PTHREAD_COND_INITIALIZER;

uint8_t *g_data;
uint8_t *g_buf;
int g_count;
char g_hosts[MAXHOST][128];
struct sockaddr g_addresses[MAXHOST];
int timeouts[MAXHOST] = {0};

int shutdown_flg = 0;

int file2hosts(const char *fname, char hosts[][128], struct sockaddr addrs[]) {
  FILE *f = fopen(fname, "r");
  if (!f) {
    perror("error opening file");
    exit(1);
  }

  char line[128] = {0};

  struct addrinfo hints, *res;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_RAW;
  hints.ai_protocol = IPPROTO_ICMP;

  int count = 0;
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    if (line[0] == '#' || !line[0])
      continue;

    printf("parsing host \"%s\"\n", line);

    int rv = getaddrinfo(line, NULL, &hints, &res);
    if (rv != 0) {
      printf("getaddrinfo error with host \"%s\": %s\n", line,
             gai_strerror(rv));
      continue;
    }

    strcpy(hosts[count], line);
    addrs[count++] = *res->ai_addr;
    if (count > MAXHOST) {
      printf("too many hosts\n");
      exit(1);
    }
  }

  printf("parsed %d hosts\n", count);
  fclose(f);
  return count;
}

long filesiz(FILE *f) {
  long cur = ftell(f);
  fseek(f, 0, SEEK_END);
  long end = ftell(f);
  fseek(f, cur, SEEK_SET);
  return end;
}

void writestatus() {
  memset(g_buf, 0, BUFSIZE);
  int index = 0;

  int i = 0;
  for (i = 0; i < g_count; i += MAXCOL) {
    for (int j = 0; j < MAXCOL; j++) {
      if(i + j >= g_count) {
        index += sprintf((char *)g_buf + index, "\x1b[46m__\x1b[0m ");
        continue;
      }
      int idx = i + j;
      if (timeouts[idx]) {
        index += sprintf((char *)g_buf + index, "\x1b[41m%02d\x1b[0m ", idx);
      } else {
        index += sprintf((char *)g_buf + index, "\x1b[42m%02d\x1b[0m ", idx);
      }
    }
    index += sprintf((char *)g_buf + index, "\n");
  }
  index += sprintf((char *)g_buf + index, "\n");

  int c = 0;
  for (int k = 0; k < g_count; k++) {
    if (timeouts[k]) {
      //index += sprintf((char *)g_buf + index, "timeout at block %i\n", i);
      c++;
    }
  }

  index += sprintf((char*)g_buf + index, "total timeouts: %d, %.2f%% of file is gone\n\n", c, ((float)c/g_count)*100);

  for (int i = 0; i < g_count; i++) {
    if (timeouts[i]) {
      index += sprintf((char *)g_buf + index, "timeout at block %i, host \"%s\"\n", i, g_hosts[i]);
    }
  }
}

void do_work(int job_id, int sock) {
  // printf("job %d\n", job_id);
  uint16_t seq = 1;
  char thing[256];
  // pthread_mutex_lock(&mutex);
  uint8_t tmp[PACKMAX];

  memcpy(tmp, g_data + job_id * PACKMAX, PACKMAX);

  int wd = sprintf(thing, "sock%02d: sending block %03d for host %-30s...   ",
                   sock, job_id, g_hosts[job_id]);
  send_request(sock, tmp, PACKMAX, job_id, seq, &g_addresses[job_id]);

  int rd = recv_response(sock, tmp, PACKMAX, job_id, seq, &g_addresses[job_id]);
  if (rd != 0)
    sprintf(thing + wd, "received %d bytes\n", rd);
  else {
    pthread_mutex_lock(&mutex);
    timeouts[job_id] = 1;
    sprintf(thing + wd, "TIMEOUT!\n");
    pthread_mutex_unlock(&mutex);
  }

  pthread_mutex_lock(&mutex);
  writestatus();
  pthread_mutex_unlock(&mutex);

  memcpy(g_data + job_id * PACKMAX, tmp, PACKMAX);
  write(STDOUT_FILENO, thing, strlen(thing));
  // usleep(1e6);
}

void *worker(void *arg) {
  while (1) {
    pthread_mutex_lock(&mutex);
    while (next_job >= total_jobs && !shutdown_flg) {
      pthread_cond_wait(&work_avl, &mutex);
    }

    if (shutdown_flg) {
      pthread_mutex_unlock(&mutex);
      break;
    }

    int job = next_job++;
    pthread_mutex_unlock(&mutex);

    do_work(job, *(int *)arg);

    if (atomic_fetch_add(&jobs_done, 1) + 1 == total_jobs) {
      pthread_cond_signal(&all_done);
    }
  }

  return NULL;
}

void execute_loop(void stuff(uint8_t *arg), uint8_t *arg) {
  (void)stuff;
  pthread_t threads[THREADS];
  int sockets[THREADS];

  struct timeval tv;
  tv.tv_sec = 0;
  tv.tv_usec = 0.5e6;

  for (int i = 0; i < THREADS; i++) {
    sockets[i] = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (sockets[i] == -1) {
      perror("sock error");
      return;
    }
    int rv = setsockopt(sockets[i], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (rv == -1) {
      perror("setsockopt");
      return;
    }
    printf("generated socked for thread %d fd %d\n", i, sockets[i]);
    pthread_create(&threads[i], NULL, worker, &sockets[i]);
  }

  for (int i = 0; i < 1500; i++) {
    pthread_mutex_lock(&mutex);
    printf("\n\nsequence %d/%d\n", i, 15);
    total_jobs = g_count;
    next_job = 0;
    jobs_done = 0;
    pthread_cond_broadcast(&work_avl);
    pthread_mutex_unlock(&mutex);

    pthread_mutex_lock(&mutex);
    while (jobs_done < total_jobs) {
      pthread_cond_wait(&all_done, &mutex);
    }
    if (stuff)
      stuff(arg);
    pthread_mutex_unlock(&mutex);
  }

  pthread_mutex_lock(&mutex);
  shutdown_flg = 1;
  pthread_cond_broadcast(&work_avl);
  pthread_mutex_unlock(&mutex);

  for (int i = 0; i < THREADS; i++) {
    close(sockets[i]);
  }
  return;
}

#include "nzeug.h"
#include <asm-generic/socket.h>
#include <bits/getopt_core.h>
#include <bits/pthreadtypes.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define THREADS 4

atomic_int next_job;
atomic_int jobs_done;
int total_jobs = 0;

pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t work_avl = PTHREAD_COND_INITIALIZER;
pthread_cond_t all_done = PTHREAD_COND_INITIALIZER;

uint8_t *g_data;
char g_hosts[MAXHOST][128];
struct sockaddr g_addresses[MAXHOST];
int timeouts[MAXHOST] = {0};

int shutdown_flg = 0;

void print_help(const char *progname) {
  printf("%s: harder drive unitily thing\n", progname);
  printf("usgae: %s [hosts_file] [file_in] [file_out]\n", progname);
  exit(2);
}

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
    if(line[0] == '#' || !line[0]) continue;

    printf("parsing host \"%s\"\n", line);

    int rv = getaddrinfo(line, NULL, &hints, &res);
    if (rv != 0) {
      printf("getaddrinfo error with host \"%s\": %s\n", line,
             gai_strerror(rv));
      continue;
    }

    strcpy(hosts[count], line);
    addrs[count++] = *res->ai_addr;
    if(count > MAXHOST) {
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

void do_work(int job_id, int sock) {
  // printf("job %d\n", job_id);
  uint16_t seq = 1;
  char thing[256];
  // pthread_mutex_lock(&mutex);
  uint8_t tmp[PACKMAX];

  memcpy(tmp, g_data + job_id * PACKMAX, PACKMAX);

  int wd = sprintf(thing, "sending block %03d for host %-25s...   ", job_id,
                   g_hosts[job_id]);
  send_request(sock, tmp, PACKMAX, job_id, seq, &g_addresses[job_id]);

  int rd = recv_response(sock, tmp, PACKMAX, job_id, seq, &g_addresses[job_id]);
  if (rd != 0)
    sprintf(thing + wd, "received %d bytes\n", rd);
  else {
    pthread_mutex_lock(&mutex);
    timeouts[job_id] = 1;
    pthread_mutex_unlock(&mutex);
  }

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

int main(int argc, char **argv) {
  int c;
  while ((c = getopt(argc, argv, "h")) != -1) {
    switch (c) {
    default:
      printf("unknown option -%c\n", optopt);
      print_help(argv[0]);
    }
  }

  if (argc - optind != 3) {
    print_help(argv[0]);
  }

  FILE *infile = fopen(argv[optind + 1], "rb");
  if (!infile) {
    printf("error opening infile %s: %s\n", argv[optind + 1], strerror(errno));
    return 1;
  }

  int outfile = open(argv[optind + 2], O_RDWR | O_CREAT, 0664);
  if (outfile < 0) {
    printf("error opening outfile %s: %s\n", argv[optind + 2], strerror(errno));
    fclose(infile);
    return 1;
  }

  int parsed = file2hosts(argv[optind], g_hosts, g_addresses);
  putc('\n', stdout);

  long fsiz = filesiz(infile);
  int count = (fsiz + PACKMAX - 1) / PACKMAX;
  printf("file size: %ldB\n", fsiz);
  printf("at the rate %dB/host, %d is/are needed\n", PACKMAX, count);

  ftruncate(outfile, PACKMAX * count);
  uint8_t *data = mmap(NULL, PACKMAX * count, PROT_READ | PROT_WRITE,
                       MAP_SHARED, outfile, 0);
  if (data == MAP_FAILED) {
    printf("buffer allocation failed\n");
    return 1;
  }
  close(outfile);

  size_t rd = fread(data, 1, fsiz, infile);
  fclose(infile);
  printf("read %zu bytes\n", rd);
  usleep(1e6);

  if (count > parsed) {
    printf("too few hosts in host file\n");
    exit(2);
  }

  struct timeval tv;
  tv.tv_usec = 0.5e6;

  g_data = data;

  pthread_t threads[THREADS];
  int sockets[THREADS];

  printf("count: %d\n", count);
  for (int i = 0; i < THREADS; i++) {
    sockets[i] = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (sockets[i] == -1) {
      perror("sock error");
      return 1;
    }
    setsockopt(sockets[i], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    pthread_create(&threads[i], NULL, worker, &sockets[i]);
  }

  for (int i = 0; i < 15; i++) {
    pthread_mutex_lock(&mutex);
    printf("\n\nsequence %d/%d\n", i, 15);
    total_jobs = count;
    next_job = 0;
    jobs_done = 0;
    pthread_cond_broadcast(&work_avl);
    pthread_mutex_unlock(&mutex);

    pthread_mutex_lock(&mutex);
    while (jobs_done < total_jobs) {
      pthread_cond_wait(&all_done, &mutex);
    }
    pthread_mutex_unlock(&mutex);
  }

  pthread_mutex_lock(&mutex);
  shutdown_flg = 1;
  pthread_cond_broadcast(&work_avl);
  pthread_mutex_unlock(&mutex);

  int timeouts_c = 0;
  for (int i = 0; i < MAXHOST; i++) {
    if (timeouts[i] == 1) {
      printf("timeout at blocks %d\n", i);
      timeouts_c++;
    }
  }

  printf("total timeouts: %d, %.2f%% of file is gone\n", timeouts_c, ((float)timeouts_c/count)*100);

  for(int i = 0; i < THREADS; i++) {
    close(sockets[i]);
  }
  return 0;
}

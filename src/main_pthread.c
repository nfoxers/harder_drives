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

#include "tzeug.h"

void print_help(const char *progname) {
  printf("%s: harder drive unitily thing\n", progname);
  printf("usgae: %s [hosts_file] [file_in] [file_out]\n", progname);
  exit(2);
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

  int statfile = open("status.txt", O_RDWR | O_CREAT, 0664);
  if (statfile < 0) {
    printf("error opening outsfile %s: %s\n", argv[optind + 2], strerror(errno));
    fclose(infile);
    return 1;
  }
  ftruncate(statfile, BUFSIZE);
  uint8_t *buf = mmap(NULL, BUFSIZE, PROT_READ | PROT_WRITE,
                       MAP_SHARED, statfile, 0);
  if (buf == MAP_FAILED) {
    printf("buffer allocation failed\n");
    return 1;
  }
  close(statfile);

  size_t rd = fread(data, 1, fsiz, infile);
  fclose(infile);
  printf("read %zu bytes\n", rd);
  usleep(1e6);

  if (count > parsed) {
    printf("too few hosts in host file\n");
    exit(2);
  }

  g_data = data;
  g_count = count;
  g_buf = buf;
  printf("count: %d\n", count);

  execute_loop(NULL, NULL);

  int timeouts_c = 0;
  for (int i = 0; i < MAXHOST; i++) {
    if (timeouts[i] == 1) {
      printf("timeout at blocks %d\n", i);
      timeouts_c++;
    }
  }

  printf("total timeouts: %d, %.2f%% of file is gone\n", timeouts_c, ((float)timeouts_c/count)*100);

  return 0;
}

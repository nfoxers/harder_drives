#include "nzeug.h"
#include <asm-generic/socket.h>
#include <bits/getopt_core.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

void print_help(const char *progname) {
  printf("%s: harder drive unitily thing\n", progname);
  printf("usgae: %s [hosts_file] [file_in] [file_out]\n", progname);
  exit(2);
}

int file2hosts(const char *fname, char hosts[][128], struct sockaddr addrs[]) {
  FILE *f = fopen(fname, "r");
  if(!f) {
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
  while(fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    printf("parsing host \"%s\"\n", line);
    
    int rv = getaddrinfo(line, NULL, &hints, &res);
    if(rv != 0) {
      printf("getaddrinfo error with host \"%s\": %s\n", line, gai_strerror(rv));
      exit(1);
    }

    strcpy(hosts[count], line);
    addrs[count++] = *res->ai_addr;
    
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

int main(int argc, char **argv) {
  int c;
  while((c = getopt(argc, argv, "h")) != -1) {
    switch(c) {
      default:
        printf("unknown option -%c\n", optopt);
        print_help(argv[0]);
    }
  }

  if(argc - optind != 3) {
    print_help(argv[0]);
  }
  
  FILE *infile = fopen(argv[optind + 1], "rb");
  if(!infile) {
    printf("error opening infile %s: %s\n", argv[optind+1], strerror(errno));
    return 1;
  }

  int outfile = open(argv[optind+2], O_RDWR | O_CREAT, 0664);
  if(outfile < 0) {
    printf("error opening outfile %s: %s\n", argv[optind+2], strerror(errno));
    free(infile);
    return 1;
  }


  long fsiz = filesiz(infile);
  int count = (fsiz + PACKMAX - 1)/PACKMAX;
  printf("file size: %ldB\n", fsiz);
  printf("at the rate %dB/host, %d is/are needed\n", PACKMAX, count);

  ftruncate(outfile, PACKMAX*count);

  uint8_t *data = mmap(
    NULL,
    PACKMAX*count,
    PROT_READ | PROT_WRITE,
    MAP_SHARED,
    outfile,
    0
  );
  if(data == MAP_FAILED) {
    printf("buffer allocation failed\n");
    return 1;
  }
  close(outfile);

  size_t rd = fread(data, 1, fsiz, infile);
  printf("read %zu bytes\n", rd);

  struct sockaddr addresses[MAXHOST];
  char hosts[MAXHOST][128];
  int parsed = file2hosts(argv[optind], hosts, addresses);

  int sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
  if(sock == -1) {
    perror("sock error");
    return 1;
  }
  usleep(0.75e6);
  printf("socket created\n");
  usleep(1e6);

  if(count > parsed) {
    printf("too few hosts in host file\n");
    exit(2);
  }

  struct timeval tv;
  tv.tv_sec = 1;
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

  pid_t pid = getpid();
  uint16_t seq = 1;
  uint8_t tmp[PACKMAX];

  for(int j = 0; j < 15; j++) {
    printf("\n\nsequence %d/%d\n", seq, 15);
    for(int i = 0; i < count; i++) {
      memcpy(tmp, data + i*PACKMAX, PACKMAX);
      
      printf("sending block %03d for host %-25s...   ", i, hosts[i]);
      send_request(sock, tmp, PACKMAX, pid+i, seq, &addresses[i]);
      
      int rd = recv_response(sock, tmp, PACKMAX, pid+i, seq, &addresses[i]);
      if(rd !=0) printf("received %d bytes\n", rd);
      memcpy(data + i*PACKMAX, tmp, PACKMAX);
      //usleep(0.1e6);
    }
    seq++;
    usleep(1e6);
  }

  printf("file saved\n");

  close(sock);
  fclose(infile);
  return 0;
}

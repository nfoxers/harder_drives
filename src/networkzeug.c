#include "nzeug.h"
#include <linux/icmp.h>
#include <stdint.h>

uint16_t prufsumme(uint8_t *data, size_t len) {
  uint32_t sum = 0;
  while(len > 1) {
    sum += (uint16_t)(data[0] << 8 | data[1]);
    data += 2;
    len -= 2;
  }
  if(len == 1) {
    sum += (uint16_t)(data[0] << 8);
  }
  while(sum >> 16) {
    sum = (sum & 0xffff) + (sum >> 16);
  }
  return (uint16_t)(~sum);
}

size_t get_iphdr_len(uint8_t *buf) {
  struct iphdr *hdr = (struct iphdr*)buf;
  return hdr->ihl * 4;
}

void send_request(int sock, void *data, size_t len, uint16_t id, uint16_t seq, struct sockaddr *saddr) {
  uint8_t *buf = malloc(PACKMAX + sizeof(struct icmphdr));
  struct icmphdr *hdr = (struct icmphdr *)buf;
  
  hdr->type = ICMP_ECHO;
  hdr->code = 0;
  hdr->checksum = 0;
  hdr->un.echo.id = htons(id);
  hdr->un.echo.sequence = htons(seq);

  memcpy((uint8_t*)hdr + sizeof(struct icmphdr), data, len);
  hdr->checksum = htons(prufsumme(buf, len + sizeof(struct icmphdr)));

  int rv = sendto(sock, buf, len + sizeof(struct icmphdr), 0, (struct sockaddr*)saddr, sizeof(struct sockaddr_in));
  if(rv == -1) {
    perror("sendto failed");
  }
  free(buf);
}

int recv_response(int sock, uint8_t *payload, size_t len, uint16_t id, uint16_t seq, struct sockaddr *saddr) {
  uint8_t *buf = malloc(PACKMAX + sizeof(struct icmphdr) + 60);
  socklen_t addrlen = sizeof(struct sockaddr_in);
  
  int maxrecv = 100;
  int rd = 0;
  while(maxrecv > 0) {
    rd = recvfrom(sock, buf, PACKMAX + sizeof(struct icmphdr) + 60, 0, (struct sockaddr*)saddr, &addrlen);
    if(rd == -1) {
      if(errno == EAGAIN || errno == EWOULDBLOCK) {
        memset(payload, 0, len);
        free(buf);
        //printf("TIMEOUT!\n");
        return 0;
      }
      perror("recvfrom failed");
    }
    struct icmphdr *hdr = (struct icmphdr *)(buf + get_iphdr_len(buf));
    if(hdr->type == ICMP_ECHOREPLY && hdr->un.echo.id == htons(id) && hdr->un.echo.sequence == htons(seq)) break;
    maxrecv--;
  }

  int lennon = get_iphdr_len(buf) + sizeof(struct icmphdr);
  memcpy(payload, buf + lennon, len);
  free(buf);
  return rd;
}

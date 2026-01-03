#include <stdlib.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <stdio.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <linux/ip.h>
#include <linux/icmp.h>
#include <unistd.h>
#include <errno.h>

#define PACKMAX 500
#define MAXHOST 100

int recv_response(int sock, uint8_t *payload, size_t len, uint16_t id, uint16_t seq, struct sockaddr *saddr);
void send_request(int sock, void *data, size_t len, uint16_t id, uint16_t seq, struct sockaddr *saddr);
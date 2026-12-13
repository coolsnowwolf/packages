// SPDX-License-Identifier: MIT
/* Request a 1905 topology report or renew AP autoconfiguration on both bands. */
#include <arpa/inet.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>

#define ETH_P_1905 0x893a

static int parse_mac(const char *s, uint8_t *mac)
{
	if (strlen(s) != 17)
		return 0;
	for (int i = 0; i < 6; i++) {
		unsigned value = 0;
		for (int j = 0; j < 2; j++) {
			char c = *s++;
			int d = c >= '0' && c <= '9' ? c - '0' :
				c >= 'a' && c <= 'f' ? c - 'a' + 10 :
				c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
			if (d < 0)
				return 0;
			value = 16 * value + d;
		}
		mac[i] = value;
		if (i < 5 && *s++ != ':')
			return 0;
	}
	return 1;
}

int main(int argc, char **argv)
{
	struct ifreq req = {0};
	struct sockaddr_ll dest = {
		.sll_family = AF_PACKET,
		.sll_protocol = htons(ETH_P_1905),
		.sll_halen = 6,
		.sll_addr = { 1, 0x80, 0xc2, 0, 0, 0x13 }
	};
	uint8_t frame[60] = {0};
	int query = argc == 4;

	if (argc < 2 || argc > 4 || (query && strcmp(argv[3], "query")) ||
	    !argv[1][0] || strlen(argv[1]) >= IFNAMSIZ ||
	    (argc >= 3 && !parse_mac(argv[2], dest.sll_addr)))
		return 2;

	int fd = socket(AF_PACKET, SOCK_RAW, 0);
	if (fd < 0)
		return 3;
	dest.sll_ifindex = if_nametoindex(argv[1]);
	if (!dest.sll_ifindex)
		return 4;
	strcpy(req.ifr_name, argv[1]);
	if (ioctl(fd, SIOCGIFHWADDR, &req))
		return 5;

	memcpy(frame, dest.sll_addr, 6);
	memcpy(frame + 6, req.ifr_hwaddr.sa_data, 6);
	memcpy(frame + 12, &dest.sll_protocol, 2);
	frame[17] = query ? 2 : 10;
	frame[21] = query ? 0x80 : 0xc0;
	if (!query) {
		/* AL MAC, supported role (registrar) and supported frequency band. */
		frame[22] = 1;
		frame[24] = 6;
		memcpy(frame + 25, frame + 6, 6);
		frame[31] = 15;
		frame[33] = 1;
		frame[35] = 16;
		frame[37] = 1;
	}
	for (int band = 0; band < (query ? 1 : 2); band++) {
		if (getrandom(frame + 18, 2, 0) != 2) {
			frame[18] = 0x7e;
			frame[19] = 0x40 + band;
		}
		frame[38] = band;
		if (sendto(fd, frame, sizeof(frame), 0, (struct sockaddr *)&dest,
			   sizeof(dest)) != sizeof(frame))
			return 6;
	}
	close(fd);
	return 0;
}

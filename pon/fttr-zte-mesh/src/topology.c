// SPDX-License-Identifier: MIT
/* Receive-only ZTE serial / operational BSS observer for the FTTR LuCI bridge. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <arpa/inet.h>
#include <linux/filter.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <sys/socket.h>
#endif
struct bss {
	char band[4], ssid[33];
};
struct node {
	uint8_t mac[6];
	char serial[13];
	time_t seen;
	unsigned nb;
	struct bss b[16];
};
static struct node nodes[32];
static unsigned nn;
static unsigned u16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static void text(FILE *f, const char *s)
{
	fputc('"', f);
	for (const unsigned char *p = (const void *)s; *p; p++) {
		if (*p == '"' || *p == '\\')
			fputc('\\', f);
		if (*p >= 32 && *p < 127)
			fputc(*p, f);
		else
			fprintf(f, "\\u%04x", *p);
	}
	fputc('"', f);
}
static int serial(const uint8_t *d, size_t n, char *out)
{
	if (n < 6 || memcmp(d, "\x00\x19\xc6\x02\x00\x09", 6))
		return 0;
	for (size_t p = 6; p + 3 <= n;) {
		unsigned type = d[p], len = u16(d + p + 1);
		p += 3;
		if (len > n - p)
			return 0;
		if (type == 0x40 && len >= 133) {
			const uint8_t *v = d + p;
			size_t q = 128;
			for (unsigned k = 0; k < 3; k++) {
				if (q >= len)
					return 0;
				unsigned l = v[q++];
				if (l > len - q)
					return 0;
				q += l;
			}
			if (q + 2 > len || u16(v + q) != 12 || q + 14 > len)
				return 0;
			for (unsigned k = 0; k < 12; k++) {
				unsigned c = v[q + 2 + k];
				if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')))
					return 0;
			}
			if (memcmp(v, v + q + 2, 12) || v[12])
				return 0;
			memcpy(out, v, 12);
			out[12] = 0;
			return 1;
		}
		p += len;
	}
	return 0;
}
static int bsses(const uint8_t *d, size_t n, struct node *x)
{
	if (!n)
		return 0;
	size_t p = 1;
	unsigned radios = d[0];
	if (radios > 8)
		return 0;
	x->nb = 0;
	for (unsigned r = 0; r < radios; r++) {
		if (p + 7 > n)
			return 0;
		const uint8_t *ruid = d + p;
		p += 6;
		unsigned count = d[p++];
		if (count > 16)
			return 0;
		for (unsigned b = 0; b < count; b++) {
			if (p + 7 > n)
				return 0;
			p += 6;
			unsigned l = d[p++];
			if (l > 32 || l > n - p || x->nb == 16)
				return 0;
			struct bss *o = &x->b[x->nb++];
			memset(o, 0, sizeof(*o));
			if (!memcmp(ruid, "MAP24G", 6))
				strcpy(o->band, "2g");
			else if (!memcmp(ruid, "MAP5GL", 6))
				strcpy(o->band, "5g");
			memcpy(o->ssid, d + p, l);
			p += l;
		}
	}
	return p == n;
}
static int packet(const uint8_t *d, size_t n)
{
	if (n < 22)
		return 0;
	size_t p = 14;
	unsigned ether = u16(d + 12), tags = 0;
	while (ether == 0x8100 || ether == 0x88a8) {
		if (++tags > 2 || p + 4 > n)
			return 0;
		ether = u16(d + p + 2);
		p += 4;
	}
	if (ether != 0x893a || p + 8 > n || d[p] || d[p + 1] || u16(d + p + 2) != 3 || d[p + 6] ||
	    !(d[p + 7] & 0x80))
		return 0;
	p += 8;
	struct node x = {0};
	memcpy(x.mac, d + 6, 6);
	int have_bss = 0, ended = 0;
	while (p + 3 <= n) {
		unsigned type = d[p], len = u16(d + p + 1);
		p += 3;
		if (len > n - p)
			return 0;
		if (!type) {
			if (len)
				return 0;
			ended = 1;
			break;
		}
		if (type == 11)
			serial(d + p, len, x.serial);
		if (type == 3 && len >= 6)
			memcpy(x.mac, d + p, 6);
		if (type == 0x83) {
			if (!bsses(d + p, len, &x))
				return 0;
			have_bss = 1;
		}
		p += len;
	}
	if (!ended || !have_bss || !x.serial[0] || (x.mac[0] & 1))
		return 0;
	unsigned k;
	for (k = 0; k < nn; k++)
		if (!memcmp(nodes[k].mac, x.mac, 6))
			break;
	if (k == nn) {
		if (nn == 32)
			return 0;
		nn++;
	}
	x.seen = time(NULL);
	nodes[k] = x;
	return 1;
}
static void snapshot(FILE *f)
{
	fprintf(f, "{\"timestamp\":%ld,\"evidence\":\"ap_operational_bss\",\"nodes\":[",
		(long)time(NULL));
	for (unsigned k = 0; k < nn; k++) {
		struct node *x = &nodes[k];
		if (k)
			fputc(',', f);
		fprintf(f,
			"{\"serial\":\"%s\",\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\",\"seen\":%ld,"
			"\"bss\":[",
			x->serial, x->mac[0], x->mac[1], x->mac[2], x->mac[3], x->mac[4], x->mac[5],
			(long)x->seen);
		for (unsigned b = 0; b < x->nb; b++) {
			if (b)
				fputc(',', f);
			fputs("{\"band\":", f);
			text(f, x->b[b].band);
			fputs(",\"ssid\":", f);
			text(f, x->b[b].ssid);
			fputc('}', f);
		}
		fputs("]}", f);
	}
	fputs("]}\n", f);
}
static int offline(const char *s)
{
	size_t n = strlen(s);
	if (n % 2 || n > 131072)
		return 2;
	uint8_t *d = malloc(n / 2 + 1);
	if (!d)
		return 2;
	for (size_t p = 0; p < n; p += 2) {
		char h[3] = {s[p], s[p + 1], 0}, *end;
		unsigned v = strtoul(h, &end, 16);
		if (*end) {
			free(d);
			return 2;
		}
		d[p / 2] = v;
	}
	int ok = packet(d, n / 2);
	free(d);
	snapshot(stdout);
	return !ok;
}
int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--decode"))
		return offline(argv[2]);
#ifdef __linux__
	if (argc != 2 || !if_nametoindex(argv[1]))
		return 2;
	int fd = socket(AF_PACKET, SOCK_RAW, htons(3));
	if (fd < 0)
		return 3;
	struct sockaddr_ll a = {0};
	a.sll_family = AF_PACKET;
	a.sll_protocol = htons(3);
	a.sll_ifindex = if_nametoindex(argv[1]);
	if (bind(fd, (void *)&a, sizeof(a)))
		return 3;
	struct sock_filter code[] = {BPF_STMT(BPF_LD | BPF_H | BPF_ABS, 12),
				     BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0x893a, 3, 0),
				     BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0x8100, 2, 0),
				     BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0x88a8, 1, 0),
				     BPF_STMT(BPF_RET | BPF_K, 0),
				     BPF_STMT(BPF_RET | BPF_K, 4096)};
	struct sock_fprog filter = {sizeof(code) / sizeof(code[0]), code};
	if (setsockopt(fd, SOL_SOCKET, SO_ATTACH_FILTER, &filter, sizeof(filter)))
		return 3;
	struct pollfd pollfd = {fd, POLLIN, 0};
	uint8_t data[4096];
	time_t last = 0;
	for (;;) {
		int ready = poll(&pollfd, 1, 1000);
		if (ready > 0) {
			ssize_t n = recv(fd, data, sizeof(data), 0);
			if (n > 0)
				packet(data, n);
		}
		time_t now = time(NULL);
		if (now - last >= 5) {
			const char *tmp = "/tmp/fttr-zte-mesh-bss.json.new";
			int out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
			if (out >= 0) {
				fchmod(out, 0600);
				FILE *f = fdopen(out, "w");
				if (f) {
					snapshot(f);
					if (!fclose(f))
						rename(tmp, "/tmp/fttr-zte-mesh-bss.json");
				} else
					close(out);
			}
			last = now;
		}
	}
#else
	return 2;
#endif
}

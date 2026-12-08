// SPDX-License-Identifier: MIT
/* MIT. AArch64 Linux helper: request 2.4/5 GHz AP autoconfiguration once.
 * No libc dependencies. Used after the local Agent's gateway is ready.
 * UAPI: Linux asm-generic/unistd.h, linux/if_packet.h, linux/if.h.
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
static long syscall6(long nr, long a, long b, long c, long d, long e, long f)
{
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d;
	register long x4 __asm__("x4") = e;
	register long x5 __asm__("x5") = f;
	register long x8 __asm__("x8") = nr;
	__asm__ volatile("svc #0"
			 : "+r"(x0)
			 : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
			 : "memory", "cc");
	return x0;
}
struct ifreq {
	char name[16];
	u8 data[24];
};
struct sockaddr_ll {
	u16 family, protocol;
	int ifindex;
	u16 hatype;
	u8 pkttype, halen, addr[8];
};
static __attribute__((noreturn)) void done(int rc)
{
	syscall6(93, rc, 0, 0, 0, 0, 0);
	__builtin_unreachable();
}
__attribute__((used, noreturn)) void main_entry(long *sp)
{
	long argc = sp[0];
	char **argv = (char **)(sp + 1);
	if (argc != 2 && argc != 3 && argc != 4)
		done(2);
	int arglen = 0;
	if (argc >= 3) {
		while (argv[2][arglen] && arglen < 18)
			++arglen;
	}
	if (argc >= 3 && arglen != 17)
		done(2);
	int query = argc == 4;
	if (query && !(argv[3][0] == 'q' && argv[3][1] == 'u' && argv[3][2] == 'e' &&
		       argv[3][3] == 'r' && argv[3][4] == 'y' && !argv[3][5]))
		done(2);
	struct ifreq request = {0};
	int n = 0;
	for (; argv[1][n] && n < 15; ++n) {
		char c = argv[1][n];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		      c == '-' || c == '_' || c == '.'))
			done(2);
		request.name[n] = c;
	}
	if (!n || argv[1][n])
		done(2);
	long fd = syscall6(198, 17, 3, 0x3a89, 0, 0, 0);
	if (fd < 0)
		done(3);
	if (syscall6(29, fd, 0x8933, (long)&request, 0, 0, 0) < 0)
		done(4);
	int index = *(int *)request.data;
	if (syscall6(29, fd, 0x8927, (long)&request, 0, 0, 0) < 0)
		done(5);
	u8 mac[6];
	for (int i = 0; i < 6; ++i)
		mac[i] = request.data[i + 2];
	u8 frame[60] = {1, 0x80, 0xc2, 0, 0, 0x13};
	for (int i = 0; i < 6; ++i)
		frame[i + 6] = mac[i];
	frame[12] = 0x89;
	frame[13] = 0x3a;
	frame[16] = 0;
	frame[17] = 10;
	frame[18] = 0x7e;
	frame[21] = 0xc0;
	frame[22] = 1;
	frame[24] = 6;
	for (int i = 0; i < 6; ++i)
		frame[i + 25] = mac[i];
	frame[31] = 15;
	frame[33] = 1;
	frame[34] = 0;
	frame[35] = 16;
	frame[37] = 1;
	struct sockaddr_ll dest = {17, 0x3a89, index, 0, 0, 6, {1, 0x80, 0xc2, 0, 0, 0x13}};
	if (argc >= 3) {
		for (int i = 0; i < 6; ++i) {
			int value = 0;
			for (int j = 0; j < 2; ++j) {
				char c = argv[2][i * 3 + j];
				int digit = c >= '0' && c <= '9'   ? c - '0'
					    : c >= 'a' && c <= 'f' ? c - 'a' + 10
					    : c >= 'A' && c <= 'F' ? c - 'A' + 10
								   : -1;
				if (digit < 0)
					done(2);
				value = value * 16 + digit;
			}
			if (i < 5 && argv[2][i * 3 + 2] != ':')
				done(2);
			frame[i] = (u8)value;
			dest.addr[i] = (u8)value;
		}
		if (argv[2][17])
			done(2);
	}
	if (query) {
		frame[17] = 2;
		frame[21] = 0x80;
		for (int i = 22; i < 60; i++)
			frame[i] = 0;
	}
	for (int band = 0; band < (query ? 1 : 2); ++band) {
		u8 mid[2];
		if (syscall6(278, (long)mid, 2, 0, 0, 0, 0) == 2) {
			frame[18] = mid[0];
			frame[19] = mid[1];
		} else
			frame[19] = (u8)(0x40 + band);
		if (!query)
			frame[38] = (u8)band;
		if (syscall6(206, fd, (long)frame, sizeof(frame), 0, (long)&dest, sizeof(dest)) !=
		    sizeof(frame))
			done(6);
	}
	syscall6(57, fd, 0, 0, 0, 0, 0);
	done(0);
}
__attribute__((naked, noreturn)) void _start(void)
{
	__asm__ volatile("mov x0, sp\nbl main_entry");
}

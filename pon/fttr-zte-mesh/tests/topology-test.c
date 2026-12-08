// SPDX-License-Identifier: MIT
#define main observer_main
#include "../src/topology.c"
#undef main
#include <assert.h>

static size_t tlv(uint8_t *d, unsigned type, const uint8_t *value, unsigned n)
{
 d[0]=type;d[1]=n>>8;d[2]=n;memcpy(d+3,value,n);return n+3;
}
int main(void)
{
 uint8_t frame[1024]={0},body[256]={0},identity[256]={0};
 const uint8_t mac[6]={2,0,0,0,0,2};
 const char id[]="ZTEG00000001";
 memcpy(frame+6,mac,6);frame[12]=0x89;frame[13]=0x3a;
 frame[17]=3;frame[21]=0x80;size_t p=22;
 p+=tlv(frame+p,3,mac,6);
 size_t q=0;body[q++]=2;
 memcpy(body+q,"MAP24G",6);q+=6;body[q++]=1;memcpy(body+q,mac,6);q+=6;
 body[q++]=4;memcpy(body+q,"N\"24",4);q+=4;
 memcpy(body+q,"MAP5GL",6);q+=6;body[q++]=1;memcpy(body+q,mac,6);q+=6;
 body[q++]=3;memcpy(body+q,"N5G",3);q+=3;
 p+=tlv(frame+p,0x83,body,q);
 size_t serial_tlv=p;
 memcpy(identity,"\x00\x19\xc6\x02\x00\x09",6);
 identity[6]=0x40;identity[7]=0;identity[8]=145;
 memcpy(identity+9,id,12);identity[9+131]=0;identity[9+132]=12;
 memcpy(identity+9+133,id,12);
 p+=tlv(frame+p,11,identity,154);frame[p++]=0;frame[p++]=0;frame[p++]=0;
 assert(packet(frame,p)==1);assert(nn==1);assert(nodes[0].nb==2);
 assert(!strcmp(nodes[0].serial,id));assert(!strcmp(nodes[0].b[0].band,"2g"));
 assert(!strcmp(nodes[0].b[1].band,"5g"));assert(!strcmp(nodes[0].b[0].ssid,"N\"24"));
 for(size_t n=0;n<p;n++)assert(!packet(frame,n));
 frame[17]=9;assert(!packet(frame,p));frame[17]=3;
 frame[21]=0;assert(!packet(frame,p));frame[21]=0x80;
 frame[serial_tlv+3+9+133]='X';assert(!packet(frame,p));
 assert(nn==1);assert(!strcmp(nodes[0].serial,id));
 struct node tmp={0};uint8_t bad[]={1,'M','A','P','2','4','G',1,0,0,0,0,0,0,33};
 assert(!bsses(bad,sizeof(bad),&tmp));
 snapshot(stdout);
 return 0;
}

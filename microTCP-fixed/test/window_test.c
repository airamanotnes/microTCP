#include "microtcp.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#define N (MICROTCP_RECVBUF_LEN * 3 + 17)
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s (errno=%d)\n",__LINE__,#x,errno); exit(1); } } while(0)
int main(void) {
    alarm(12); unsigned char data[N], got[N]; memset(data,0x93,sizeof(data));
    microtcp_sock_t s=microtcp_socket(AF_INET,0,0); CHECK(s.sd>=0);
    struct sockaddr_in a={0}; a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(microtcp_bind(&s,(struct sockaddr *)&a,sizeof(a))==0);
    socklen_t len=sizeof(a); CHECK(getsockname(s.sd,(struct sockaddr *)&a,&len)==0);
    pid_t pid=fork(); CHECK(pid>=0);
    if(!pid) {
        microtcp_close(&s); microtcp_sock_t c=microtcp_socket(AF_INET,0,0); CHECK(c.sd>=0);
        CHECK(microtcp_connect(&c,(struct sockaddr *)&a,sizeof(a))==0);
        CHECK(microtcp_send(&c,data,sizeof(data),0)==sizeof(data));
        CHECK(microtcp_shutdown(&c,SHUT_RDWR)==0); return 0;
    }
    CHECK(microtcp_accept(&s,NULL,0)==0);
    /* Delay application reads. Then read in small pieces and exercise window updates. */
    struct timespec delay={0,30000000}; size_t pos=0;
    while(pos<sizeof(got)) {
        ssize_t r=microtcp_recv(&s,got+pos, sizeof(got)-pos<257?sizeof(got)-pos:257,0);
        CHECK(r>0); pos+=(size_t)r; nanosleep(&delay,NULL);
    }
    CHECK(memcmp(data,got,sizeof(data))==0); CHECK(microtcp_recv(&s,got,1,0)==0);
    CHECK(microtcp_shutdown(&s,SHUT_RDWR)==0);
    int status; CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==0);
    puts("PASS: delayed reader, small receive chunks, receive-buffer capacity and flow control");
    return 0;
}

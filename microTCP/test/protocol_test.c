#include "microtcp.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <errno.h>
#define N 65537
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s (errno=%d)\n",__LINE__,#x,errno); exit(1); } } while(0)
static void exact(microtcp_sock_t *s, unsigned char *b, size_t n) {
    size_t i=0; while(i<n) { ssize_t r=microtcp_recv(s,b+i,n-i,0); CHECK(r>0); i+=(size_t)r; }
}
int main(void) {
    alarm(15); unsigned char src[N], dst[N]; for(size_t i=0;i<N;i++) src[i]=(unsigned char)(i*31u+7u);
    microtcp_sock_t server=microtcp_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); CHECK(server.sd>=0);
    struct sockaddr_in a={0}; a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(microtcp_bind(&server,(struct sockaddr *)&a,sizeof(a))==0);
    socklen_t len=sizeof(a); CHECK(getsockname(server.sd,(struct sockaddr *)&a,&len)==0);
    pid_t pid=fork(); CHECK(pid>=0);
    if(!pid) {
        microtcp_close(&server);
        microtcp_sock_t c=microtcp_socket(AF_INET,0,0); CHECK(c.sd>=0);
        CHECK(microtcp_connect(&c,(struct sockaddr *)&a,sizeof(a))==0);
        CHECK(microtcp_send(&c,src,N,0)==N); exact(&c,dst,N); CHECK(memcmp(src,dst,N)==0);
        CHECK(microtcp_shutdown(&c,SHUT_RDWR)==0); CHECK(c.sd==-1 && c.recvbuf==NULL); return 0;
    }
    CHECK(microtcp_accept(&server,NULL,0)==0);
    exact(&server,dst,N); CHECK(memcmp(src,dst,N)==0);
    CHECK(microtcp_send(&server,dst,N,0)==N);
    CHECK(microtcp_recv(&server,dst,1,0)==0);
    CHECK(microtcp_shutdown(&server,SHUT_RDWR)==0);
    int status; CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==0);
    puts("PASS: handshake, bidirectional 65537-byte transfer, integrity, EOF, FIN and cleanup"); return 0;
}

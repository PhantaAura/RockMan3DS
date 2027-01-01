/* Update worker only. Use TLS 1.2 with SNI, certificate and hostname checks.
 * Only the release endpoint can redirect, once, to the release asset host. */
#include "update_http.h"
#include "update_roots.h"
#include "report_http.h"
#include "report_root.h"
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>
#include <time.h>
#ifdef __3DS__
#include <3ds.h>
#include <malloc.h>
#endif

/* Only one network worker can run at a time. Read diagnostics after joining. */
static int net_detail;
int network_detail(void){return net_detail;}

static int random_bytes(void *unused, unsigned char *buf, size_t size) {
    (void)unused;
#ifdef __3DS__
    return R_SUCCEEDED(sslcGenerateRandomData(buf,size)) ? 0 : -1;
#else
    arc4random_buf(buf,size);
    return 0;
#endif
}
static uint64_t now_ms(void) {
#ifdef __3DS__
    return osGetTime();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
#endif
}
typedef struct {
    int fd;
    int (*cancelled)(void);
    uint64_t end;
    const char *body;
    char *receipt;
} Transfer;

static int ready(Transfer *t,int events) {
    struct pollfd p={t->fd,events,0};
    uint64_t start=now_ms();
    while(!t->cancelled() && now_ms()<t->end && now_ms()-start<10000) {
        int n=poll(&p,1,100);
        if(n>0)return (p.revents&events)!=0;
        if(n<0 && errno!=EINTR)break;
    }
    return 0;
}
static int send_tls(void *arg,const unsigned char *p,size_t n) {
    Transfer *t=arg;
    if(!ready(t,POLLOUT))return -1;
    int r=send(t->fd,p,n,0);
    return r<0 && (errno==EAGAIN || errno==EINTR) ? MBEDTLS_ERR_SSL_WANT_WRITE : r;
}
static int recv_tls(void *arg,unsigned char *p,size_t n) {
    Transfer *t=arg;
    if(!ready(t,POLLIN))return -1;
    int r=recv(t->fd,p,n,0);
    return r<0 && (errno==EAGAIN || errno==EINTR) ? MBEDTLS_ERR_SSL_WANT_READ : r;
}
static int retry_io(int r) {
    return r==MBEDTLS_ERR_SSL_WANT_READ || r==MBEDTLS_ERR_SSL_WANT_WRITE;
}

#ifdef __3DS__
/* SOC DNS calls cannot be cancelled. Only one network job runs at once.
 * A timed-out lookup retains its own hostname, results and SOC memory
 * until the next job can join it. Never retain a report or Transfer. */
static struct {
    Thread thread;
    void *pool;
    char host[128];
    struct addrinfo *list;
    struct sockaddr_in fallback;
    int detail;
} dns;

static void resolve_host(void *unused) {
    (void)unused;
    struct addrinfo hints={0};
    hints.ai_family=AF_INET;
    hints.ai_socktype=SOCK_STREAM;
    dns.detail=getaddrinfo(dns.host,"443",&hints,&dns.list);
    if(!dns.detail && dns.list)return;
    struct hostent *answer=gethostbyname(dns.host);
    if(!answer || answer->h_addrtype!=AF_INET || answer->h_length!=4 ||
       !answer->h_addr_list || !answer->h_addr_list[0])return;
    dns.fallback.sin_family=AF_INET;
    dns.fallback.sin_port=htons(443);
    memcpy(&dns.fallback.sin_addr,answer->h_addr_list[0],4);
}

static int reap_dns(void) {
    if(!dns.thread)return 1;
    if(R_FAILED(threadJoin(dns.thread,0)))return 0;
    threadFree(dns.thread);
    if(dns.list)freeaddrinfo(dns.list);
    socExit();
    free(dns.pool);
    memset(&dns,0,sizeof(dns));
    return 1;
}

static int lookup(Transfer *t,const char *host) {
    if(dns.thread || strlen(host)>=sizeof(dns.host))return NET_DNS;
    memset(&dns,0,sizeof(dns));
    strcpy(dns.host,host);
    dns.thread=threadCreate(resolve_host,NULL,16384,0x36,-2,false);
    if(!dns.thread)return NET_SERVICE;
    /* Count waits too, since the console clock can change. */
    for(int i=0;i<200 && now_ms()<t->end;i++){
        if(t->cancelled())return NET_CANCEL;
        if(R_SUCCEEDED(threadJoin(dns.thread,25000000ULL))){
            threadFree(dns.thread);
            dns.thread=NULL;
            net_detail=dns.detail;
            return dns.list || dns.fallback.sin_family ? NET_OK : NET_DNS;
        }
    }
    net_detail=ETIMEDOUT;
    return NET_DNS;
}
#endif

static int fetch(Transfer *t,const char *host,char url[3072],uint8_t *data,
                 uint32_t capacity,uint32_t *received,int allow_redirect) {
    struct addrinfo fallback={0},*list=NULL;
#ifdef __3DS__
    int resolved=lookup(t,host);
    if(resolved!=NET_OK)return resolved;
    list=dns.list;
    dns.list=NULL;
    if(!list){
        fallback.ai_addr=(struct sockaddr*)&dns.fallback;
        fallback.ai_addrlen=sizeof dns.fallback;
        list=&fallback;
    }
#else
    struct addrinfo hints={0};
    hints.ai_family=AF_INET;
    hints.ai_socktype=SOCK_STREAM;
    net_detail=getaddrinfo(host,"443",&hints,&list);
    if(net_detail || !list)return NET_DNS;
#endif
    for(struct addrinfo *a=list;a && !t->cancelled();a=a->ai_next) {
        t->fd=socket(AF_INET,SOCK_STREAM,0);
        if(t->fd<0)continue;
        int err=0;
        socklen_t len=sizeof(err);
        if(fcntl(t->fd,F_SETFL,O_NONBLOCK)>=0 &&
           (!connect(t->fd,a->ai_addr,a->ai_addrlen) ||
            ((errno==EINPROGRESS || errno==EWOULDBLOCK || errno==EALREADY) && ready(t,POLLOUT) &&
             !getsockopt(t->fd,SOL_SOCKET,SO_ERROR,&err,&len) && !err)))break;
        net_detail=err?err:errno;
        close(t->fd);
        t->fd=-1;
    }
    if(list!=&fallback)freeaddrinfo(list);
    if(t->fd<0)return NET_CONNECT;
    net_detail=0;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config cfg;
    mbedtls_x509_crt roots;
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&cfg);
    mbedtls_x509_crt_init(&roots);
    int result=NET_TLS,r;
    if((t->body && mbedtls_x509_crt_parse(&roots,report_root,sizeof(report_root))) ||
       mbedtls_x509_crt_parse(&roots,update_roots,sizeof(update_roots)) ||
       mbedtls_ssl_config_defaults(&cfg,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,
                                   MBEDTLS_SSL_PRESET_DEFAULT))goto done;
    mbedtls_ssl_conf_min_version(&cfg,MBEDTLS_SSL_MAJOR_VERSION_3,MBEDTLS_SSL_MINOR_VERSION_3);
    mbedtls_ssl_conf_ca_chain(&cfg,&roots,NULL);
    mbedtls_ssl_conf_authmode(&cfg,MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_rng(&cfg,random_bytes,NULL);
    if(mbedtls_ssl_setup(&ssl,&cfg) || mbedtls_ssl_set_hostname(&ssl,host))goto done;
    mbedtls_ssl_set_bio(&ssl,t,send_tls,recv_tls,NULL);
    do r=mbedtls_ssl_handshake(&ssl); while(retry_io(r));
    if(r || mbedtls_ssl_get_verify_result(&ssl)){
        net_detail=r?r:(int)mbedtls_ssl_get_verify_result(&ssl);
        goto done;
    }
    result=NET_RESPONSE;
    /* Request identity encoding and a length-delimited reply. Never accept a
     * truncated body as a complete release or follow an arbitrary Location. */
    char buf[8192];
    int size=snprintf(buf,sizeof(buf),"GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: RockManDash2\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
                      url+8+strlen(host),host);
    if(t->body)size=snprintf(buf,sizeof buf,
        "POST /v1/dash2/reports HTTP/1.1\r\nHost: %s\r\nContent-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: %u\r\nConnection: close\r\n\r\n%s",host,(unsigned)strlen(t->body),t->body);
    if(size<=0 || size>=(int)sizeof(buf))goto done;
    for(int pos=0;pos<size;pos+=r) {
        do r=mbedtls_ssl_write(&ssl,(unsigned char*)buf+pos,size-pos);while(retry_io(r));
        if(r<=0)goto done;
    }
    size_t used=0;
    char *end;
    do {
        do r=mbedtls_ssl_read(&ssl,(unsigned char*)buf+used,sizeof(buf)-1-used);while(retry_io(r));
        if(r<=0)goto done;
        used+=r;
        buf[used]=0;
        end=strstr(buf,"\r\n\r\n");
    }while(!end && used<sizeof(buf)-1);
    if(!end)goto done;
    int status=0;
    if(sscanf(buf,"HTTP/1.%*d %d",&status)!=1)goto done;
    net_detail=status;
    *end=0;
    if(t->body){
        if(status==429)result=NET_LIMIT;
        if(status!=201)goto done;
        for(char *line=strstr(buf,"\r\n");line;line=strstr(line+2,"\r\n")){
            if(strncasecmp(line+2,"X-Report-ID: ",13))continue;
            const char *id=line+15;
            if(strspn(id,"0123456789abcdef")!=12 || (id[12] && id[12]!='\r'))goto done;
            memcpy(t->receipt,id,12); t->receipt[12]=0;result=NET_OK;
            break;
        }
        goto done;
    }
    char *save=NULL,*location=NULL;
    size_t length=0;
    for(char *line=strtok_r(buf,"\r\n",&save);line;line=strtok_r(NULL,"\r\n",&save)) {
        if(!strncasecmp(line,"Location: ",10))location=line+10;
        if(!strncasecmp(line,"Content-Length: ",16)) {
            char *tail;
            length=strtoul(line+16,&tail,10);
            if(*tail)goto done;
        }
        if(!strncasecmp(line,"Transfer-Encoding:",18))goto done;
    }
    if(allow_redirect && (status==302 || status==301 || status==307) &&
       location && strlen(location)<3072 &&
       strstr(location,"https://release-assets.githubusercontent.com/")==location) {
        strcpy(url,location);
        result=-1;
        goto done;
    }
    if(status!=200 || !length || length>capacity)goto done;
    size_t got=used-(size_t)(end+4-buf);
    if(got>length)goto done;
    memcpy(data,end+4,got);
    while(got<length) {
        if(t->cancelled())goto done;
        do r=mbedtls_ssl_read(&ssl,data+got,length-got);while(retry_io(r));
        if(r<=0)goto done;
        got+=r;
    }
    *received=got;
    result=NET_OK;
done:
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&cfg);
    mbedtls_x509_crt_free(&roots);
    close(t->fd);
    t->fd=-1;
    return result;
}

static int perform(const char *host,const char *body,char *receipt,char url[3072],uint8_t *data,uint32_t capacity,uint32_t *received,
                int download,int (*cancelled)(void)) {

    net_detail=0;
    if(cancelled())return NET_CANCEL;
    if(strncmp(url,"https://",8) || strncmp(url+8,host,strlen(host)) ||
       url[8+strlen(host)]!='/')return NET_RESPONSE;
#ifdef __3DS__
    if(!reap_dns())return NET_DNS;
    /* Wi-Fi association can finish after app startup or HOME resume.
     * AC status is advisory. Never reject a working socket based on it. */
    if(R_SUCCEEDED(acInit())){
        for(int retry=0; retry<20 && !cancelled();retry++){
            u32 status=0;
            if(R_FAILED(ACU_GetStatus(&status)) || status==3)break;
            svcSleepThread(100000000LL);
        }
        acExit();
    }
    if(cancelled())return NET_CANCEL;
    void *pool=memalign(4096,0x40000);
    if(!pool)return NET_SERVICE;
    net_detail=socInit(pool,0x40000);
    if(R_FAILED(net_detail)){free(pool);return NET_SERVICE;}
    net_detail=sslcInit(0);
    if(R_FAILED(net_detail)){socExit();free(pool);return NET_SERVICE;}
#endif
    Transfer t={-1,cancelled,now_ms()+(download?120000:20000),body,receipt};
    int rc=fetch(&t,host,url,data,capacity,received,download);
    if(rc==-1 && !cancelled())rc=fetch(&t,"release-assets.githubusercontent.com",url,data,capacity,received,0);
#ifdef __3DS__
    sslcExit();
    if(dns.thread)dns.pool=pool;
    else {socExit();free(pool);}
#endif
    return cancelled()?NET_CANCEL:rc;
}


int release_get(char url[3072],uint8_t *data,uint32_t capacity,uint32_t *received,
                int download,int (*cancelled)(void)){
    const char *host=download?"github.com":"phantaaura.github.io";
    if(!download && !strcmp(url,UPDATE_MIRROR))host="raw.githubusercontent.com";
    *received=0;
    return perform(host,NULL,NULL,url,data,capacity,received,download,cancelled);
}
int report_post(const char *body,char receipt[13],int (*cancelled)(void)){
    char url[3072]="https://" REPORT_HOST "/v1/dash2/reports";
    if(!REPORT_HOST[0] || !body || !*body || strlen(body)>6144)return NET_RESPONSE;
    receipt[0]=0;
    return perform(REPORT_HOST,body,receipt,url,NULL,0,NULL,0,cancelled);
}

#include <mbedtls/sha256.h>
int digest_matches(const uint8_t *data, uint32_t size, const char *expected) {
    unsigned char hash[32];
    char hex[65];
    if(mbedtls_sha256_ret(data,size,hash,0))return 0;
    for(int i=0;i<32;i++) snprintf(hex+2*i,3,"%02x",hash[i]);
    return !strcmp(hex,expected);
}

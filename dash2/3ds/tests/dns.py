from pathlib import Path
import tempfile, subprocess
def section(name,start,end):
    src=(Path(__file__).resolve().parents[1]/'src/online'/name).read_text()
    return src[src.index(start):src.index(end,src.index(start))]
def run(code):
    with tempfile.TemporaryDirectory() as tmp:
        file=Path(tmp)/'dns.c'
        file.write_text('#include <stdint.h>\n#include <stdlib.h>\n#include <string.h>\n#include <assert.h>\n#include <errno.h>\n'+code)
        subprocess.run(['cc','-fsanitize=address,undefined',str(file),'-o',tmp+'/dns'],check=True)
        subprocess.run([tmp+'/dns'],check=True)
# Run the console DNS lifetime code with a stalled OS lookup. No traffic.
run('''
#include <netdb.h>
#include <netinet/in.h>
enum { NET_OK, NET_SERVICE, NET_DNS, NET_CANCEL };
typedef void *Thread;
typedef struct {int (*cancelled)(void);uint64_t end;} Transfer;
static int net_detail,finished,joins,freed,exits,cancel;
static int cancelled(void){return cancel;}
static uint64_t now_ms(void){return 1;}
#define R_FAILED(x) ((x)<0)
#define R_SUCCEEDED(x) ((x)>=0)
#define threadCreate(...) ((void*)1)
static int threadJoin(Thread id,uint64_t ns){assert(id);joins++;return finished?0:-1;}
static void threadFree(Thread id){assert(finished);freed++;}
static void socExit(void){assert(finished);exits++;}
''' + section('update_http.c','/* SOC DNS calls','#endif\n\nstatic int fetch') + '''
int main(void){
    Transfer t={cancelled,5000};
    assert(lookup(&t,"a")==NET_DNS && joins==200 && dns.thread);
    dns.pool=malloc(16);assert(!reap_dns() && !exits && !freed);
    assert(lookup(&t,"b")==NET_DNS && !strcmp(dns.host,"a"));
    finished=1;assert(reap_dns() && exits==1 && freed==1);
    cancel=1;finished=0;
    assert(lookup(&t,"a")==NET_CANCEL && dns.thread && !reap_dns());
    finished=1;assert(reap_dns() && exits==2 && freed==2);
    cancel=0;assert(lookup(&t,"c")==NET_DNS && !dns.thread && freed==3);
}
''')
print('PASS stalled DNS timeout, cancellation, deferred SOC cleanup and retry')

/* Drive the pinned framework module dispatcher with a genuine waiting child.
 * No CIC access and no QNX binaries are executed in this test. */
#define LINK_HOST
#include "../../companion/launcher.c"
#include "runtime/modules.h"
#include "runtime/plugin_ini.h"
#include <assert.h>
#include <spawn.h>
#include <stdlib.h>

extern char **environ;
static pthread_t hmi;
static int child, release_spawn, entering;
static const CicFwModuleV1 *load_module(const char *path) {
    assert(!strcmp(path,LINK_DIR "/link.so"));
    return cicfw_module_query();
}
static int spawn_test(const char *id,const char *path,char *const argv[]) {
    assert(!pthread_equal(hmi,pthread_self()));
    assert(!strcmp(id,"sport-link") && !strcmp(path,LINK_PATH));
    assert(!strcmp(path,argv[0]) && atoi(argv[1])==getpid() && !argv[2]);
    __atomic_store_n(&entering,1,__ATOMIC_RELEASE);
    while (!__atomic_load_n(&release_spawn,__ATOMIC_ACQUIRE)) usleep(1000);
    char *cmd[]={"sleep","12",NULL};
    pid_t pid;
    assert(!posix_spawn(&pid,"/bin/sleep",NULL,NULL,cmd,environ));
    child=pid;
    return pid;
}
#define UNTIL(test) do {unsigned spins=0; while (!(test)) {assert(++spins<4000); usleep(1000);} } while(0)
int main(void) {
    CfPlugin p;
    char ini[CF_INI_MAX],rows_buf[2][CF_ROW_MAX];
    FILE *f=fopen("companion/plugin.ini","rb");
    assert(f);
    unsigned n=(unsigned)fread(ini,1,sizeof ini,f);
    fclose(f);
    assert(cf_ini_parse(ini,n,&p)==CF_INI_OK);
    assert(!strcmp(p.id,"sport-link") && !strcmp(p.entry,"link.so") &&
           !strcmp(p.version,LINK_VERSION) && p.type==CF_TYPE_NATIVE && p.autostart);
    CfModEnv e={.load=load_module,.spawn_logged=spawn_test};
    hmi=pthread_self();
    cf_mod_set_env(&e);
    for (int i=0; i<3; i++) {
        child=entering=release_spawn=0;
        int slot=cf_mod_open(p.id,LINK_DIR,p.entry);
        assert(slot>=0 && cf_mod_data_mask()==0);
        UNTIL(__atomic_load_n(&entering,__ATOMIC_ACQUIRE));
        assert(cf_mod_open(p.id,LINK_DIR,p.entry)==slot);
        assert(cf_mod_rows_for_route(slot,rows_buf,2,1)==1);
        assert(strstr(rows_buf[0],"starting"));
        if (i==0) {
            /* Shutdown before spawn returns. Synchronous waits would deadlock. */
            cf_mod_shutdown(p.id);
            assert(cf_mod_open(p.id,LINK_DIR,p.entry)==CF_MOD_ERR_INIT);
        }
        __atomic_store_n(&release_spawn,1,__ATOMIC_RELEASE);
        if (i) {
            UNTIL(read_flag(status)==RUNNING);
            assert(cf_mod_rows_for_route(slot,rows_buf,2,1)==1 && strstr(rows_buf[0],"running"));
            if (i==1) cf_mod_shutdown(p.id);
            else cf_mod_shutdown_all();
        }
        UNTIL(!read_flag(busy));
        int status;
        assert(child>1 && waitpid(child,&status,WNOHANG)==-1 && errno==ECHILD);
    }
    assert(cf_mod_open(p.id,LINK_DIR "-updated",p.entry)==CF_MOD_ERR_RESTART);
    return 0;
}

/* SPDX-License-Identifier: GPL-2.0-only */
/* Observe the real terminal-file rename, before reap() can do any more work.
 * Link with --wrap=rename and --wrap=fork; no scheduling sleeps are needed.
 * The caller supplies a new, empty private directory and a process timeout. */
#define NANO_LIBRARY
#include "nano-net.c"

static int observing, force_fork_failure, forced_forks;
static int terminal_publications, failures;
static const char *case_name, *expected_worker, *expected_music;
static const char *expected_response;

int __real_rename(const char *old_name, const char *new_name);
pid_t __real_fork(void);

static void check(int condition, const char *reason)
{
 if(!condition){fprintf(stderr,"FAIL [%s]: %s\n",case_name,reason);failures++;}
}

static int file_equals(const char *name, const char *expected)
{
 char contents[256];
 int n=read_bounded(run_dir,name,contents,sizeof contents);
 return n>=0&&!strcmp(contents,expected);
}

int __wrap_rename(const char *old_name, const char *new_name)
{
 int rc=__real_rename(old_name,new_name),saved_errno=errno;
 const char *name=strrchr(new_name,'/');
 if(observing&&!rc&&name&&!strcmp(name+1,"spotify-worker.txt")){
  char worker[64];
  int n=read_bounded(run_dir,"spotify-worker.txt",worker,sizeof worker);
  check(n>=0,"published worker status could not be read");
  if(n>=0&&strcmp(worker,"RUNNING\n")){
   terminal_publications++;
   check(!strcmp(worker,expected_worker),"wrong terminal worker status");
   check(file_equals("music-status.txt",expected_music),
         "terminal worker marker appeared before the final music status");
   if(expected_response)check(file_equals("music-response.txt",expected_response),
         "terminal worker marker appeared before the correlated native response");
   check(spotify_job==0,"terminal worker marker retained an active job");
  }
 }
 errno=saved_errno;
 return rc;
}

pid_t __wrap_fork(void)
{
 if(force_fork_failure){forced_forks++;errno=EAGAIN;return -1;}
 return __real_fork();
}

static int begin_case(const char *name, const char *worker, const char *music)
{
 case_name=name;expected_worker=worker;expected_music=music;
 expected_response=NULL;memset(&music_job,0,sizeof music_job);
 observing=0;terminal_publications=0;spotify_job=0;
 if(atomic(run_dir,"spotify-worker.txt","RUNNING\n")||
    atomic(run_dir,"music-status.txt",
           "Spotify request running; controls remain available.\n")){
  check(0,"could not prepare status files");return 0;
 }
 return 1;
}

static void finish_case(int previous_failures)
{
 check(terminal_publications==1,"expected exactly one terminal publication");
 check(file_equals("spotify-worker.txt",expected_worker),"wrong final worker status");
 check(file_equals("music-status.txt",expected_music),"wrong final music status");
 check(spotify_job==0,"job was not cleared");
 if(failures==previous_failures)printf("PASS: Spotify status publication / %s\n",case_name);
}

static void reaped_case(int kind)
{
 const char *names[]={"success","worker failure","worker signal"};
 const char *messages[]={"Spotify request completed.\n",
                        "Spotify request failed; see result below.\n",
                        "Spotify request stopped; see result below.\n"};
 int before=failures;
 if(!begin_case(names[kind],kind?"FAILED\n":"DONE\n",messages[kind]))return;
 pid_t child=__real_fork();
 if(child==0){
  if(kind==2){
   sigset_t unblocked;
   sigemptyset(&unblocked);sigaddset(&unblocked,SIGTERM);
   signal(SIGTERM,SIG_DFL);sigprocmask(SIG_UNBLOCK,&unblocked,NULL);
   raise(SIGTERM);_exit(125);
  }
  _exit(kind);
 }
 if(child<0){check(0,"could not create fixture child");return;}
 spotify_job=child;
 siginfo_t info={0};int rc;
 /* Leave the exited child waitable so production reap() owns its status. */
 do{rc=waitid(P_PID,child,&info,WEXITED|WNOWAIT);}while(rc<0&&errno==EINTR);
 if(rc<0){
  check(0,"waitid failed");kill(child,SIGKILL);
  while(waitpid(child,NULL,0)<0&&errno==EINTR){}
  spotify_job=0;return;
 }
 check(info.si_pid==child,"wrong fixture child was observed");
 check(kind==2?info.si_code==CLD_KILLED&&info.si_status==SIGTERM:
               info.si_code==CLD_EXITED&&info.si_status==kind,
       "fixture child did not reach the expected exit condition");
 observing=1;reap();observing=0;
 errno=0;rc=waitpid(child,NULL,WNOHANG);
 check(rc==-1&&errno==ECHILD,"production reap did not reap the fixture child");
 finish_case(before);
}

static void fork_failure_case(void)
{
 int before=failures;
 if(!begin_case("fork failure","FAILED\n","Spotify request could not start.\n"))return;
 forced_forks=0;force_fork_failure=1;observing=1;
 int rc=spotify_start_worker(-1,"spotify_devices",NULL);
 observing=0;force_fork_failure=0;
 check(rc==-1,"fork failure was not returned to the caller");
 check(forced_forks==1,"expected exactly one forced fork failure");
 finish_case(before);
}

static void native_result_case(int kind)
{
 int before=failures;
 const char *name=kind==0?"native completion":kind==1?"native alarm preemption":"native fork failure";
 const char *message=kind==0?"Spotify request completed.\n":kind==1?
  "Music request stopped: alarm has priority.\n":"Spotify request could not start.\n";
 if(!begin_case(name,kind?"FAILED\n":"DONE\n",message))return;
 expected_response=kind?"PD10MUSIC 2 correlated FAILED\n":"PD10MUSIC 2 correlated DONE\n";
 music_job.active=music_job.playback=1;strcpy(music_job.id,"correlated");
 if(kind==2){
  force_fork_failure=1;observing=1;
  check(spotify_start_worker(-1,"native_music",NULL)==-1,"native fork failure was not returned");
  observing=0;force_fork_failure=0;memset(&music_job,0,sizeof music_job);
 }else{
  pid_t child=__real_fork();
  if(child==0){if(kind==1){for(;;)pause();}_exit(0);}
  if(child<0){check(0,"could not create native fixture child");return;}
  spotify_job=child;
  if(kind==0){siginfo_t info={0};int rc;do{rc=waitid(P_PID,child,&info,WEXITED|WNOWAIT);}while(rc<0&&errno==EINTR);check(!rc,"native fixture wait failed");}
  observing=1;if(kind==1)music_alarm_preempt();else reap();observing=0;
  errno=0;check(waitpid(child,NULL,WNOHANG)==-1&&errno==ECHILD,"native child not reaped");
  check(!music_job.active,"native job not cleared");
 }
 finish_case(before);
}

static int private_empty_directory(const char *directory)
{
 struct stat st;
 size_t length=strlen(directory);
 if(!length||directory[0]!='/'||directory[length-1]=='/'||length>sizeof run_dir-64||
    lstat(directory,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||
    (st.st_mode&0777)!=0700)return 0;
 DIR *dir=opendir(directory);if(!dir)return 0;
 int empty=1;struct dirent *entry;
 errno=0;
 while((entry=readdir(dir))){
  if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,"..")){empty=0;break;}
 }
 if(errno)empty=0;
 if(closedir(dir))empty=0;
 return empty;
}

int main(int argc, char **argv)
{
 if(argc!=2||!private_empty_directory(argv[1])){
  fputs("Usage: test-spotify-status PRIVATE_EMPTY_DIRECTORY\n",stderr);return 2;
 }
 umask(077);test_mode=1;
 snprintf(run_dir,sizeof run_dir,"%s",argv[1]);
 for(int kind=0;kind<3;kind++)reaped_case(kind);
 fork_failure_case();
 for(int kind=0;kind<3;kind++)native_result_case(kind);
 return failures?1:0;
}

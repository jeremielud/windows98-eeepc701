// A small Win32 console program without a C library: text, file, floating point, threads.
typedef unsigned long D; typedef void *H;
#define I __declspec(dllimport)
#define S __stdcall
I H S GetStdHandle(D); I int S WriteFile(H,const void*,D,D*,void*); I int S ReadFile(H,void*,D,D*,void*); I D S GetVersion(void); I void S ExitProcess(D);
I H S CreateFileA(const char*,D,D,void*,D,D,H); I int S CloseHandle(H); I D S GetTickCount(void); I D S SetFilePointer(H,long,long*,D);
I H S CreateThread(void*,D,D(S*)(void*),void*,D,D*); I D S WaitForSingleObject(H,D); I void*S HeapAlloc(H,D,D); I H S GetProcessHeap(void);
int _fltused;
static H o; static void t(const char*s){D n=0,k;while(s[n])n++;WriteFile(o,s,n,&k,0);}
static void u(D v){char b[12];int i=11;b[i]=0;do b[--i]='0'+v%10;while(v/=10);t(b+i);}
static volatile D sum;
static D S job(void*p){for(D i=1;i<=1000;i++)sum+=i*(D)p;return 7;}
int entry(void){
 D n,id,v=GetVersion(),t0=GetTickCount();char b[32];o=GetStdHandle((D)-11);
 t("Hello from Windows ");u(v&255);t(".");u(v>>8&255);t("\r\n");
 H f=CreateFileA("C:\\TEST.TXT",0xC0000000,0,0,2,0,0);WriteFile(f,"writings",8,&n,0);SetFilePointer(f,0,0,0);n=0;ReadFile(f,b,8,&n,0);b[n]=0;CloseHandle(f);t("fichier: ");t(b);t("\r\n");
 H h=CreateThread(0,0,job,(void*)2,0,&id);WaitForSingleObject(h,(D)-1);t("thread: ");u(sum);t("\r\n");
 double x=1;for(int i=0;i<30;i++)x=(x+2/x)/2;t("root of 2 x 1e6: ");u((D)(x*1e6));t("\r\n");
 D *m=HeapAlloc(GetProcessHeap(),8,4000000);for(D i=0;i<1000000;i++)m[i]=i*2654435761u;D c=0;for(int k=0;k<20;k++)for(D i=0;i<1000000;i++)c=c*31+m[i];t("calcul: ");u(c);t("\r\n");
 D g=GetTickCount();for(D i=0;i<100000;i++)GetVersion();t("100000 API calls: ");u(GetTickCount()-g);t(" ms\r\n");
 t("total: ");u(GetTickCount()-t0);t(" ms\r\n");ExitProcess(5);}

// Simulator of the 2C23T (AT32F403A, ST7789 on XMC, W25Q on SPI2, keys) for r8 and DOOM.APP
#include <unicorn/unicorn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
static uc_engine *uc;
static uint64_t cyc, tick_at, tick_per, t0_dwt; static int st_on;
static double CPI=1.35; static uint32_t HZ=240000000;
static uint32_t vtor=0x08007000; static uint8_t *nor; static uint32_t nor_sz=8<<20;
static uint8_t sram[0x38000], flash[0x100000];
// ---- registers
static uint32_t dma_isr;static void lcd_cmd(int c);static void lcd_dat(uint16_t d);
static uint32_t gpio_cr[7][2], gpio_od[7]={0}, idr[7];
static uint32_t gen[0x40000/4];     // 0x40000000..0x4003ffff plain storage
static uint32_t scs[0x1000/4];
static int trace;
// ---- LCD
static uint16_t gram[320][240]; static uint8_t madctl; static int lcmd, lpar; static uint8_t par[8];
static int cs,ce,rs_,re,cx,cy; static uint64_t pix, frames, ramwr;
static void lcd_cmd(int c){lcmd=c;lpar=0; if(c==0x2C){cx=cs;cy=rs_;ramwr++;}}
static void lcd_dat(uint16_t d){
  if(lcmd==0x2C){ // CASET counter fastest
    int col,row; int a=cx,b=cy;
    if(madctl&0x20){row=a;col=b;}else{col=a;row=b;}
    if(madctl&0x80)row=319-row; if(madctl&0x40)col=239-col;
    if(row>=0&&row<320&&col>=0&&col<240)gram[row][col]=d;
    pix++;
    if(++cx>ce){cx=cs;if(++cy>re)cy=rs_;}
    return;}
  if(lpar<8)par[lpar]=d; lpar++;
  if(lcmd==0x36&&lpar==1)madctl=d;
  if(lcmd==0x2A&&lpar==4){cs=par[0]<<8|par[1];ce=par[2]<<8|par[3];}
  if(lcmd==0x2B&&lpar==4){rs_=par[0]<<8|par[1];re=par[2]<<8|par[3];}
}
static void shot(const char*n){FILE*f=fopen(n,"wb");fprintf(f,"P6\n320 240\n255\n");
  for(int y=0;y<240;y++)for(int x=0;x<320;x++){uint16_t p=gram[319-x][y];uint8_t o[3]={(p>>11)*255/31,((p>>5)&63)*255/63,(p&31)*255/31};fwrite(o,1,3,f);}fclose(f);}
// ---- NOR
static int ncs=1; static uint8_t ncmd; static uint32_t naddr; static int nidx; static int wel; static uint64_t busy_until;
static uint64_t nor_bytes,nor_tx; static uint32_t erased[64],nerased; static uint8_t page[256]; static int pcount;
static uint8_t nor_x(uint8_t v){ if(ncs)return 0xff; int i=nidx++; uint8_t r=0xff;
  if(!i){ncmd=v;naddr=0;pcount=0;nor_tx++;return 0xff;}
  if(ncmd==0x9f){r=i==1?0xef:i==2?0x40:nor_sz==4<<20?0x16:nor_sz==8<<20?0x17:0x18;return r;}
  if(ncmd==0x90)return i<4?0xff:(i&1)?(nor_sz==4<<20?0x15:nor_sz==8<<20?0x16:0x17):0xef;
  if(ncmd==0x05)return (cyc<busy_until)|wel<<1;
  if(ncmd==0x03||ncmd==0x02||ncmd==0x20||ncmd==0x0b){ if(i<=3){naddr=naddr<<8|v;return 0xff;}
    if(ncmd==0x0b&&i==4)return 0xff;
    if(ncmd==0x03||ncmd==0x0b){nor_bytes++;return nor[(naddr++)%nor_sz];}
    if(ncmd==0x02&&pcount<256)page[pcount++]=v; }
  return 0xff;}
static void nor_desel(void){ if(ncs)return; ncs=1;
  if(ncmd==6)wel=1; if(ncmd==4)wel=0;
  if(ncmd==0x20&&wel&&nidx==4){uint32_t a=naddr&~4095u&(nor_sz-1);memset(nor+a,0xff,4096);wel=0;busy_until=cyc+HZ/20;if(nerased<64)erased[nerased]=a;nerased++;}
  if(ncmd==2&&wel){uint32_t a=naddr;for(int i=0;i<pcount;i++){uint32_t q=(a&~255u)|((a+i)&255);nor[q]&=page[i];}wel=0;busy_until=cyc+HZ/2500;}
}
// SPI2 with timing: shift register + buffer
static uint32_t sc1; static int rxne,ovr; static uint8_t rxd; static int sh,buf,bufv; static uint64_t sh_end; static uint8_t shv; static uint64_t overruns, spi_early;
static uint64_t bytecyc(void){return 8ull*2*(2u<<((sc1>>3)&7));} // APB1 = AHB/2
static void spi_run(void){ while(sh&&cyc>=sh_end){ uint8_t r=nor_x(shv); if(rxne){overruns++;}else{rxd=r;} rxne=1; if(buf){buf=0;shv=bufv;sh_end+=bytecyc();}else sh=0; } }
static uint32_t spi_rd(uint32_t o){spi_run(); if(o==0)return sc1; if(o==8){ uint32_t s=(rxne?1:0)|(buf?0:2)|(sh?0x80:0); if(!rxne&&sh) {uint64_t left=sh_end-cyc; cyc+=left>12?6:left;} return s;}
  if(o==12){rxne=0;return rxd;} return 0;}
static void spi_wr(uint32_t o,uint32_t v){spi_run(); if(o==0)sc1=v; if(o==12){ if(!sh){sh=1;shv=v;sh_end=cyc+bytecyc();}else if(!buf){buf=1;bufv=v;}else spi_early++; } }
// ---- GPIO
static uint32_t gpio_rd(int p,uint32_t o){ if(o==8)return idr[p]; if(o==12)return gpio_od[p]; if(o<8)return gpio_cr[p][o/4]; return 0;}
static int pwr=1; static uint64_t pwr_drop;
static void gpio_set(int p,uint32_t s,uint32_t c){ uint32_t old=gpio_od[p]; gpio_od[p]=(old|s)&~c; if((s&c))gpio_od[p]|=s;
  uint32_t n=gpio_od[p]; if(p==1){ if(!(n&0x1000)&&(old&0x1000||ncs)){spi_run();if(ncs){ncs=0;nidx=0;}} if((n&0x1000))  {spi_run(); if(sh)fprintf(stderr,"CS raised mid-byte\n"); nor_desel();}
    if((old&4)&&!(n&4)){pwr=0;pwr_drop=cyc;} if(n&4)pwr=1; } }
static uint64_t rd(uc_engine*u,uint64_t o,unsigned s,void*d){ cyc+=2; uint32_t a=0x40000000u+o; 
  if(a>=0x40010800&&a<0x40012400)return gpio_rd((a-0x40010800)/0x400,a&0x3ff);
  if(a>=0x40003800&&a<0x40003c00)return spi_rd(a&0x3ff);
  if(a==0x40000024)return cyc/(HZ/1000000); // TMR2 count 1 MHz
  uint32_t v= a<0x40040000?gen[(a-0x40000000)/4]:0;
  if(a==0x40021000)v|=(v&(1<<16))<<1|(v&(1<<24))<<1|2; if(a==0x40021004)v=(v&~12u)|(v&3)<<2;
  if(a==0x40000010)v=((int32_t)((uint32_t)(cyc/(HZ/1000000))-gen[0x34/4])>=0&&(gen[0xC/4]&2))?2:0;
  if(a==0x40020000)v=dma_isr;
  if(a==0x4002200c)v=0; if(a>=0x40012400&&a<0x40012c00&&(a&0xff)==8)v&=~0xcu;
  return s==4?v:s==2?(v>>((a&2)*8))&0xffff:(v>>((a&3)*8))&0xff;}
static void wr(uc_engine*u,uint64_t o,unsigned s,uint64_t v,void*d){ cyc+=2; uint32_t a=0x40000000u+o;
  if(a>=0x40010800&&a<0x40012400){int p=(a-0x40010800)/0x400;uint32_t r=a&0x3ff; if(r<8)gpio_cr[p][r/4]=v; else if(r==12)gpio_set(p,v,~v&0xffff); else if(r==0x10)gpio_set(p,v&0xffff,v>>16); else if(r==0x14)gpio_set(p,0,v&0xffff); return;}
  if(a>=0x40003800&&a<0x40003c00){spi_wr(a&0x3ff,v);return;}
  if(a>=0x40022000&&a<0x40022100){ static int w; if(!w++)fprintf(stderr,"INTERNAL FLASH controller write %x=%x\n",a,(unsigned)v);}
  if(a<0x40040000)gen[(a-0x40000000)/4]=v;
  if(a==0x40020004)dma_isr&=~v;
  if(a==0x40020008&&(v&1)&&(v&(1<<14))){uint32_t n=gen[0x2000C/4],m=gen[0x20014/4],p=gen[0x20010/4];for(;n;n--,m+=(v&0x80)?2:0){uint16_t px=0;uc_mem_read(u,m,&px,2);if(p==0x60020000)lcd_dat(px);else if(p==0x6001fffe)lcd_cmd(px);cyc+=8;}dma_isr|=2;gen[0x2000C/4]=0;}}
static uint64_t lrd(uc_engine*u,uint64_t o,unsigned s,void*d){return 0;}
static void lwr(uc_engine*u,uint64_t o,unsigned s,uint64_t v,void*d){ cyc+=5; uint32_t a=0x60000000u+o; if(a==0x6001fffe)lcd_cmd(v&0xff); else if(a==0x60020000)lcd_dat(v);}
static uint64_t srd(uc_engine*u,uint64_t o,unsigned s,void*d){ uint32_t a=0xE0000000u+o; if(a==0xE0001004)return (uint32_t)(cyc-t0_dwt); if(a==0xE000E010)return st_on?7:0; if(a>=0xE000E000&&a<0xE000F000)return scs[(a-0xE000E000)/4]; return 0;}

static void swr(uc_engine*u,uint64_t o,unsigned s,uint64_t v,void*d){ uint32_t a=0xE0000000u+o; if(a==0xE0001004)t0_dwt=cyc-v; if(a==0xE000E010){st_on=(v&3)==3;tick_at=cyc+tick_per;} if(a==0xE000E014)tick_per=v+1; if(a==0xE000ED08)vtor=v; if(a==0xE000ED0C)fprintf(stderr,"AIRCR reset %x\n",(unsigned)v);
  if(a>=0xE000E100&&a<0xE000E120){scs[(a-0xE000E000)/4]|=v;return;} if(a>=0xE000E180&&a<0xE000E1A0){scs[(a-0xE000E080)/4]&=~v;return;}
  if(a>=0xE000E000&&a<0xE000F000)scs[(a-0xE000E000)/4]=v;}
static int scope,trans,where=-1; static uint32_t frame_ps; static float fps_[33];
static int t2due(void){ return (gen[0x0C/4]&2)&&(int32_t)((uint32_t)(cyc/(HZ/1000000))-gen[0x34/4])>=0&&(scs[0x100/4]>>28&1);}
static int in_irq; static uint64_t next_ev=~0ull; static uint32_t scopepc; static int done; static uint64_t blocks;
static void block(uc_engine*u,uint64_t a,uint32_t sz,void*d){ cyc+=(uint64_t)(sz/2*CPI*0.85)+1; blocks++;
  if(cyc>=next_ev)uc_emu_stop(u); else if(st_on&&!in_irq&&cyc>=tick_at){uint32_t p=0;uc_reg_read(u,UC_ARM_REG_PRIMASK,&p);if(!p)uc_emu_stop(u);}
  if(scope){ if((blocks&15)==0&&!in_irq&&t2due()){uint32_t p=0;uc_reg_read(u,UC_ARM_REG_PRIMASK,&p);if(!p)uc_emu_stop(u);} int w=a<0x10000000?0:(a>=0x20008000&&vtor==0x20008000)?1:where; if(w!=where){where=w;printf("%8.0f ms running in %s, pc %x\n",cyc/(HZ/1000.),w?"DOOM (RAM)":"oscilloscope (flash)",(unsigned)a);fflush(stdout);} return; }
  if(a>=0x08007000&&a<0x08100000&&!scopepc){scopepc=a;done=1;uc_emu_stop(u);} }
static int exc_ret; static int hf; static void intr(uc_engine*u,uint32_t n,void*d){ if(n==1||n==3||n==4){hf=1;uc_emu_stop(u);} else if(n==8){exc_ret=1;uc_emu_stop(u);} else {uint32_t pc;uc_reg_read(u,UC_ARM_REG_PC,&pc);fprintf(stderr,"exception %u at %x\n",n,pc);done=2;uc_emu_stop(u);} }
static int badmem(uc_engine*u,uc_mem_type t,uint64_t a,int s,int64_t v,void*d){uint32_t pc,lr;uc_reg_read(u,UC_ARM_REG_PC,&pc);uc_reg_read(u,UC_ARM_REG_LR,&lr);fprintf(stderr,"bad access type %d at %llx size %d pc %x lr %x\n",t,(unsigned long long)a,s,pc,lr);done=2;return 0;}
static uint32_t R(int r){uint32_t v=0;uc_reg_read(uc,r,&v);return v;} static void W(int r,uint32_t v){uc_reg_write(uc,r,&v);}
static uint32_t m32(uint32_t a){uint32_t v=0;uc_mem_read(uc,a,&v,4);return v;}
static void irq_enter(int vec){ uint32_t fp;if(scope){for(int i=0;i<32;i++)uc_reg_read(uc,UC_ARM_REG_S0+i,&fps_[i]);uc_reg_read(uc,UC_ARM_REG_FPSCR,&fps_[32]);} uint32_t sp=R(UC_ARM_REG_SP); int al=(sp&4)!=0; sp=(sp-32)&~7u; uint32_t x=R(UC_ARM_REG_XPSR);
  uint32_t f[8]={R(UC_ARM_REG_R0),R(UC_ARM_REG_R1),R(UC_ARM_REG_R2),R(UC_ARM_REG_R3),R(UC_ARM_REG_R12),R(UC_ARM_REG_LR),R(UC_ARM_REG_PC),(x&0xfe00fc00)|1<<24|al<<9};
  uc_mem_write(uc,sp,f,32);W(UC_ARM_REG_SP,sp);W(UC_ARM_REG_LR,0xFFFFFFF9);W(UC_ARM_REG_XPSR,1<<24|vec);W(UC_ARM_REG_IPSR,vec);W(UC_ARM_REG_PC,m32(vtor+4*vec)|1);in_irq=1;cyc+=12;}
static void irq_leave(void){ uint32_t sp=R(UC_ARM_REG_SP); uint32_t f[8]; uc_mem_read(uc,sp,f,32); W(UC_ARM_REG_IPSR,0);
  W(UC_ARM_REG_R0,f[0]);W(UC_ARM_REG_R1,f[1]);W(UC_ARM_REG_R2,f[2]);W(UC_ARM_REG_R3,f[3]);W(UC_ARM_REG_R12,f[4]);W(UC_ARM_REG_LR,f[5]);
  W(UC_ARM_REG_SP,sp+32+((f[7]>>9&1)?4:0)); uint32_t x=(f[7]&0xfe00fc00)|1<<24; W(UC_ARM_REG_XPSR,x); W(UC_ARM_REG_PC,f[6]|1); in_irq=0;cyc+=12;if(scope){for(int i=0;i<32;i++)uc_reg_write(uc,UC_ARM_REG_S0+i,&fps_[i]);uc_reg_write(uc,UC_ARM_REG_FPSCR,&fps_[32]);}}
// ---- keys
static const struct{const char*n;int p,b,h;}K[]={{"MOVE",1,6,0},{"F2",1,7,0},{"F3",2,14,0},{"F4",4,1,1},{"AUTO",1,9,0},{"MENU",4,4,0},{"LEFT",2,15,0},{"RIGHT",4,5,0},{"UP",4,6,0},{"DOWN",0,3,0},{"OK",2,13,0},{"CH1",1,8,0},{"CH2",4,2,0},{"SAVE",4,3,0},{"POWER",3,3,0}};
static void key(const char*n,int down){for(unsigned i=0;i<15;i++)if(!strcmp(K[i].n,n)){int hi=down?K[i].h:!K[i].h; if(hi)idr[K[i].p]|=1u<<K[i].b;else idr[K[i].p]&=~(1u<<K[i].b);return;}fprintf(stderr,"key? %s\n",n);exit(1);}
static struct ev{double t;char w[16],a[128];}E[4000];static int ne,ie;
int main(int c,char**v){ // sim nor.img scope.bin app|scope[:pc] script [nor_out]
  FILE*f=fopen(v[1],"rb");fseek(f,0,2);nor_sz=ftell(f);rewind(f);nor=malloc(nor_sz);fread(nor,1,nor_sz,f);fclose(f);
  memset(flash,0xff,sizeof flash); f=fopen(v[2],"rb");fread(flash+0x7000,1,sizeof flash-0x7000,f);fclose(f);
  f=fopen(v[4],"r");char l[256];while(fgets(l,256,f)){struct ev*e=&E[ne];if(sscanf(l,"%lf %15s %127s",&e->t,e->w,e->a)>=2)ne++;}fclose(f);
  for(int i=0;i<7;i++)idr[i]=0xffff;idr[4]&=~2u;
  uc_open(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS,&uc);uc_ctl_set_cpu_model(uc,UC_CPU_ARM_CORTEX_M4);
  uc_mem_map_ptr(uc,0x20000000,sizeof sram,UC_PROT_ALL,sram);uc_mem_map_ptr(uc,0x08000000,sizeof flash,UC_PROT_READ|UC_PROT_EXEC,flash);
  uc_mmio_map(uc,0x40000000,0x40000,rd,0,wr,0);uc_mem_map(uc,0xA0000000,0x10000,UC_PROT_ALL);uc_mmio_map(uc,0x60000000,0x40000,lrd,0,lwr,0);uc_mmio_map(uc,0xE0000000,0x100000,srd,0,swr,0);
  gen[0x21004/4]=0; uint32_t cfg=2|1<<31|(4u<<8)|(4u<<11)|1<<16|1<<17|11<<18|3u<<29; gen[0x21004/4]=cfg; // 240 MHz
  gen[0xC28/4]=71;gen[0xC2C/4]=999;gen[0xC34/4]=600;gen[0xC20/4]=1; madctl=0xA0;
  for(int i=0;i<320;i++)for(int j=0;j<240;j++)gram[i][j]=0x1234;
  gpio_od[1]=0x1004;
  uc_hook h;uc_hook_add(uc,&h,UC_HOOK_BLOCK,block,0,1,0);uc_hook_add(uc,&h,UC_HOOK_INTR,intr,0,1,0);uc_hook_add(uc,&h,UC_HOOK_MEM_INVALID,badmem,0,1,0);
  // DOOM.APP
  f=fopen(v[3],"rb");uint32_t hd[8]={0};if(f){fread(hd,4,8,f);fread(sram+0x8000,1,hd[4],f);fclose(f);}
  memset(sram,0xA5,0x8000);memset(sram+0x8000+hd[4],0xA5,sizeof sram-0x8000-hd[4]);
  W(UC_ARM_REG_SP,hd[6]);W(UC_ARM_REG_PRIMASK,1);W(UC_ARM_REG_PC,hd[7]);vtor=hd[3];
  if(!strcmp(v[3],"scope")||c>6){scope=1;} if(c>6||scope){}
  if(scope){vtor=0x08007000;W(UC_ARM_REG_SP,m32(vtor));W(UC_ARM_REG_PC,m32(vtor+4));W(UC_ARM_REG_PRIMASK,0);memset(sram,0xA5,sizeof sram);gpio_od[1]=0x1000;}
  uint64_t lastf=0,lastp=0;double lastt=0;
  while(!done){
    while(ie<ne&&cyc>=E[ie].t*(HZ/1000.)){struct ev*e=&E[ie++];double t=cyc/(HZ/1000.);
      if(!strcmp(e->w,"down"))key(e->a,1);else if(!strcmp(e->w,"up"))key(e->a,0);
      else if(!strcmp(e->w,"shot")){char n[200];snprintf(n,200,"%s.ppm",e->a);shot(n);printf("%8.0f ms shot %s, pc %x, full-screen pixels/s %.1f, nor %llu B, overruns %llu\n",t,e->a,R(UC_ARM_REG_PC),(pix-lastp)/64000./((t-lastt)/1000),(unsigned long long)nor_bytes,(unsigned long long)overruns);lastp=pix;lastt=t;fflush(stdout);}
      else if(!strcmp(e->w,"poke")){uint32_t a,x;sscanf(e->a,"%x=%x",&a,&x);uc_mem_write(uc,a,&x,4);uc_ctl_flush_tb(uc);}
      else if(!strcmp(e->w,"peek")){uint32_t a;sscanf(e->a,"%x",&a);printf("%8.0f ms [%x]=%x\n",t,a,m32(a));}
      else if(!strcmp(e->w,"pos")){int x,y;unsigned an;sscanf(e->a,"%d,%d,%u",&x,&y,&an);uint32_t mo=m32(0x200007c0);int32_t b[8];uc_mem_read(uc,mo,b,32);b[0]=x*65536;b[1]=y*65536;b[3]=b[4]=0;b[6]=(int32_t)(uint32_t)((uint64_t)an*0x100000000ull/360);uc_mem_write(uc,mo,b,32);printf("%8.0f ms pos mo %x\n",t,mo);} else if(!strcmp(e->w,"end"))done=3;}
    if(done)break; next_ev=ie<ne?(uint64_t)(E[ie].t*(HZ/1000.)):~0ull;
    if(st_on&&!in_irq&&cyc>=tick_at&&!R(UC_ARM_REG_PRIMASK)){while(tick_at<=cyc)tick_at+=tick_per;irq_enter(15);}
    if(scope&&!in_irq&&t2due()&&!R(UC_ARM_REG_PRIMASK))irq_enter(44);
    uint32_t pc=R(UC_ARM_REG_PC); uint16_t ins=0;uc_mem_read(uc,pc&~1u,&ins,2);
    if(ins==0xbf30){uint64_t t=tick_at<next_ev?tick_at:next_ev;if(st_on){if(t>cyc)cyc=t;}else cyc+=HZ/20000;W(UC_ARM_REG_PC,(pc+2)|1);continue;}
    int pm=R(UC_ARM_REG_PRIMASK); (void)pm;
    uc_err e=uc_emu_start(uc,pc|1,0xfffffffe,0,0);
    if(exc_ret){exc_ret=0;irq_leave();continue;}
    if(hf){hf=0;printf("HardFault at pc %x (in irq %d)\n",R(UC_ARM_REG_PC),in_irq);irq_enter(3);done=0;continue;}
    if(e==UC_ERR_INSN_INVALID||e==UC_ERR_EXCEPTION){printf("HardFault at pc %x (in irq %d)\n",R(UC_ARM_REG_PC),in_irq);irq_enter(3);continue;}
    if(e){fprintf(stderr,"uc: %s pc %x\n",uc_strerror(e),R(UC_ARM_REG_PC));done=2;}
  }
  printf("end %d at %.0f ms, pc %x sp %x lr %x primask %u ipsr %x control %x vtor %x, scope pc %x\n",done,cyc/(HZ/1000.),R(UC_ARM_REG_PC),R(UC_ARM_REG_SP),R(UC_ARM_REG_LR),R(UC_ARM_REG_PRIMASK),R(UC_ARM_REG_IPSR),R(UC_ARM_REG_CONTROL),vtor,scopepc);
  printf("erases %u:",nerased);for(unsigned i=0;i<nerased&&i<64;i++)printf(" %x",erased[i]);printf("\noverruns %llu dropped tx %llu power hold %d backlight %u/%u\n",(unsigned long long)overruns,(unsigned long long)spi_early,(gpio_od[1]>>2)&1,gen[0xC34/4],gen[0xC2C/4]+1);
  shot("last.ppm"); if(c>5){f=fopen(v[5],"wb");fwrite(nor,1,nor_sz,f);fclose(f);} return done==2;}
